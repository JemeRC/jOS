"""Generate a small, deterministic raw image for the jOS storage tests."""
import argparse
import struct
import subprocess
import tempfile
import uuid
import zlib
from pathlib import Path

SECTOR = 512
SECTORS = 4096
START = 2048
OFFSET = START * SECTOR
SCRATCH_TYPE = bytes.fromhex("4a4f5354455354418053435241544348")
DISK_ID = uuid.UUID("bb245313-3884-45e2-ab8c-498f9fdc5944").bytes_le
PART_ID = uuid.UUID("f59fb947-2bc0-443a-b11a-eb99253bee70").bytes_le
MARKER = b"jOS sector one\n"
REPLACEMENT = b"jOS saved data\n"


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


def image():
    disk = gpt_image(SECTORS, SCRATCH_TYPE, START, START + 1, "jOS scratch")
    for i, marker in enumerate((MARKER, b"jOS sector two\n")):
        at = OFFSET + i * SECTOR
        disk[at:at+SECTOR] = marker.ljust(SECTOR-1, b" ") + b"\n"
    return disk


def verify(data, saved=False):
    expected = image()
    if saved:
        expected[OFFSET:OFFSET+len(REPLACEMENT)] = REPLACEMENT
    if data != expected:
        raise RuntimeError("Storage image differs from the expected full disk contents")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--check", action="store_true", help="run a host test with a temporary image")
    parser.add_argument("--reuse", action="store_true", help="reuse a verified scratch image")
    args = parser.parse_args()
    if args.check:
        with tempfile.NamedTemporaryFile() as f:
            f.write(image())
            f.flush()
            subprocess.run([str(args.path.resolve()), f.name], check=True)
    elif args.reuse and args.path.exists():
        if args.path.is_symlink() or not args.path.is_file() or args.path.stat().st_size != SECTORS*SECTOR:
            parser.error("Expected a regular jOS scratch image")
        current = args.path.read_bytes()
        expected = image()
        expected[OFFSET:OFFSET+1024] = current[OFFSET:OFFSET+1024]
        if current != expected:
            parser.error("Existing disk differs outside the scratch partition")
    else:
        with args.path.open("xb") as f:
            f.write(image())
