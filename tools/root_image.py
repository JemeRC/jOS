"""Create a dedicated, one-time jOS root image. Never rewrite an existing disk."""
import argparse
from pathlib import Path
import struct
import uuid
import zlib

SECTOR = 512
DISK_ID = uuid.UUID("bb245313-3884-45e2-ab8c-498f9fdc5944").bytes_le
PART_ID = uuid.UUID("f59fb947-2bc0-443a-b11a-eb99253bee70").bytes_le


def gpt_image(sectors, type_id, start, last, name):
    disk = bytearray(sectors * SECTOR)
    struct.pack_into("<B3sB3sII", disk, 446, 0, b"\x00\x02\x00", 0xee,
                     b"\xff\xff\xff", 1, sectors - 1)
    disk[510:512] = b"\x55\xaa"
    entries = bytearray(128 * 128)
    struct.pack_into("<16s16sQQQ72s", entries, 0, type_id, PART_ID,
                     start, last, 0, name.encode("utf-16le"))
    for current, other, table in [(1, sectors - 1, 2), (sectors - 1, 1, sectors - 33)]:
        header = bytearray(92)
        struct.pack_into("<8sIIIIQQQQ16sQIII", header, 0, b"EFI PART", 0x10000,
                         92, 0, 0, current, other, 34, sectors - 34, DISK_ID,
                         table, 128, 128, zlib.crc32(entries))
        struct.pack_into("<I", header, 16, zlib.crc32(header))
        disk[current * SECTOR:current * SECTOR + len(header)] = header
        disk[table * SECTOR:table * SECTOR + len(entries)] = entries
    return disk


SECTORS, START, SIZE, RESERVED, TABLE = 75776, 2048, 71680, 32, 560
TYPE = bytes.fromhex("4a4f53464154334280564f4c554d4531")
BASE = START * 512
FAT = BASE + RESERVED * 512
DATA = FAT + 2 * TABLE * 512
END = BASE + SIZE * 512
CLUSTERS = (END - DATA) // 512


def fat_image(name):
    disk = gpt_image(SECTORS, TYPE, START, START + SIZE - 1, name)
    boot = bytearray(512)
    boot[:11] = b"\xeb\x58\x90JOSFAT32"
    struct.pack_into("<HBHBHHBHHHII", boot, 11, 512, 1, RESERVED, 2, 0,
                     0, 0xf8, 0, 63, 255, START, SIZE)
    struct.pack_into("<IHHIHH", boot, 36, TABLE, 0, 0, 2, 1, 6)
    struct.pack_into("<BBBI11s8s", boot, 64, 0x80, 0, 0x29, 0x4a4f5332,
                     b"NO NAME    ", b"FAT32   ")
    boot[510:] = b"\x55\xaa"
    info = bytearray(512)
    struct.pack_into("<I", info, 0, 0x41615252)
    struct.pack_into("<III", info, 484, 0x61417272, CLUSTERS - 1, 3)
    info[510:] = b"\x55\xaa"
    for off in (BASE, BASE + 6*512):
        disk[off:off+512] = boot
        disk[off+512:off+1024] = info
        disk[off+1534:off+1536] = b"\x55\xaa"
    for off in (FAT, FAT + TABLE*512):
        struct.pack_into("<III", disk, off, 0x0ffffff8, 0xffffffff, 0x0fffffff)
    return disk


def check_geometry(data, name):
    original = fat_image(name)
    if (len(data) != len(original) or data[:BASE+512] != original[:BASE+512]
            or data[END:] != original[END:]
            or data[BASE+6*512:BASE+7*512] != original[BASE+6*512:BASE+7*512]):
        raise ValueError(f"Unexpected GPT or boot sectors. Expected a separate {name} image.")


def check_layout(data, name):
    check_geometry(data, name)
    if data[FAT:FAT+TABLE*512] != data[FAT+TABLE*512:DATA]:
        raise ValueError("The FAT mirrors differ. Inspect the stopped VM image with tools/check_root.py")


ROOT_NAME = "jOS Root"


def root_image():
    disk = fat_image(ROOT_NAME)
    # The kernel installs the native CPU profile once. A zero-length
    # marker distinguishes a new volume from an empty or damaged system.
    disk[DATA:DATA+11] = b"JOS     NEW"
    disk[DATA+11] = 0x20
    struct.pack_into("<HH", disk, DATA+16, 33, 33)
    struct.pack_into("<H", disk, DATA+24, 33)
    return disk


def prepare(path):
    if path.is_symlink() or path.exists():
        if path.is_symlink() or not path.is_file() or path.stat().st_size != SECTORS*512:
            raise ValueError(f"Expected a regular {SECTORS*512}-byte jOS root image at {path}")
        check_layout(path.read_bytes(), ROOT_NAME)
        return
    with path.open("xb") as stream:
        stream.write(root_image())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    try:
        prepare(parser.parse_args().path)
    except (OSError, ValueError) as error:
        parser.error(str(error))
