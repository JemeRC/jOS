"""A separate GPT + FAT32 disk for the jOS filesystem preview."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from storage_image import gpt_image

SECTORS, START, SIZE, RESERVED, TABLE = 75776, 2048, 71680, 32, 560
TYPE = bytes.fromhex("4a4f53464154334280564f4c554d4531")
BASE = START * 512
FAT = BASE + RESERVED * 512
DATA = FAT + 2 * TABLE * 512
END = BASE + SIZE * 512
CLUSTERS = (END - DATA) // 512


def image(home=False):
    name = "jOS Home" if home else "jOS FAT32"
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


def check_layout(data, home=False):
    original = image(home)
    if (len(data) != len(original) or data[:BASE+512] != original[:BASE+512]
            or data[END:] != original[END:]
            or data[BASE+6*512:BASE+7*512] != original[BASE+6*512:BASE+7*512]):
        raise ValueError("Unexpected GPT or boot sectors. Use a separate jOS FAT32 image.")
    if data[FAT:FAT+TABLE*512] != data[FAT+TABLE*512:DATA]:
        raise ValueError("The FAT mirrors differ")


def verify(data, expected, home=False):
    """Walk both directory and file chains independently from the guest."""
    check_layout(data, home)
    fat = [x & 0x0fffffff for x in struct.unpack_from(f"<{CLUSTERS+2}I", data, FAT)]
    used = set()

    def chain(c):
        result = bytearray()
        while True:
            if c in used or not 2 <= c < len(fat):
                raise ValueError(f"Bad or repeated cluster {c}")
            used.add(c)
            off = DATA + (c-2)*512
            result += data[off:off+512]
            c = fat[c]
            if c >= 0x0ffffff8:
                return result

    files = {}

    def walk(cluster, prefix):
        entries = chain(cluster)
        records = []
        for i in range(0, len(entries), 32):
            e = entries[i:i+32]
            if not e[0]:
                break
            if e[0] != 0xe5 and e[11] == 0x0f:
                records.append(e)
                continue
            if e[0] in (0xe5, 46) or e[11] & 8:
                if records:
                    raise ValueError("Orphan long name")
                continue
            name = e[:8].rstrip()
            if e[8:11].strip():
                name += b"." + e[8:11].rstrip()
            component = name.decode().lower()
            if records:
                checksum = 0
                for octet in e[:11]:
                    checksum = ((checksum >> 1) + (checksum & 1)*128 + octet) & 255
                units = bytearray()
                for seq, rec in enumerate(reversed(records), 1):
                    ordinal = seq + (64 if seq == len(records) else 0)
                    if (rec[0] != ordinal or rec[13] != checksum or rec[12]
                            or rec[26:28] != b"\0\0"):
                        raise ValueError("Invalid long-name records")
                    units += rec[1:11] + rec[14:26] + rec[28:32]
                component, zero, rest = units.decode("utf-16le").partition("\0")
                if (zero and rest.strip("\uffff")) or (len(component)+12)//13 != len(records):
                    raise ValueError("Invalid long-name padding")
                records.clear()
            path = prefix + component
            if path in files:
                raise ValueError("Duplicate file")
            first = (int.from_bytes(e[20:22], "little") << 16) | int.from_bytes(e[26:28], "little")
            if e[11] & 16:
                walk(first, path + "/")
            else:
                size = int.from_bytes(e[28:], "little")
                contents = chain(first) if first else b""
                if len(contents) != ((size+511)//512)*512:
                    raise ValueError(f"Unexpected chain length for {path}")
                files[path] = contents[:size]

        if records:
            raise ValueError("Dangling long-name entries")

    walk(2, "/")
    if files != expected:
        raise ValueError(f"Unexpected FAT32 file names or contents {list(files)}")
    if used != {c for c in range(2,len(fat)) if fat[c]}:
        raise ValueError("Leaked clusters")
    for off in (BASE+512, BASE+7*512):
        if struct.unpack_from("<I", data, off+488)[0] != CLUSTERS-len(used):
            raise ValueError("Incorrect FSInfo free count")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--home", action="store_true", help="opt in to a persistent /home")
    args = parser.parse_args()
    if args.check:
        with tempfile.TemporaryDirectory() as tmp:
            disk = Path(tmp) / "fat32.img"
            disk.write_bytes(image())
            for mode in ("write", "read"):
                subprocess.run([str(args.path.resolve()), str(disk), mode], check=True)
                verify(disk.read_bytes(), {"/docs/save.txt": b"jOS persists\n"})
            print("FAT32 remount, read-only restart and independent disk checks passed")
            disk.write_bytes(image(home=True))
            for mode in ("home-ambiguous", "home-degraded", "home-invalid", "home-write", "home-read", "home-corrupt"):
                subprocess.run([str(args.path.resolve()), str(disk), mode], check=True)
            verify(disk.read_bytes(), {"/My first note.txt": b"jOS persists\n"}, home=True)
            # A matching GPT name on an unrelated type must never opt in.
            foreign = gpt_image(SECTORS, b"unrelated type!!", START, START + SIZE - 1, "jOS Home")
            foreign[BASE:END] = disk.read_bytes()[BASE:END]
            disk.write_bytes(foreign)
            subprocess.run([str(args.path.resolve()), str(disk), "home-foreign"], check=True)
            print("FAT32 home persistence, read-only restart and fallback checks passed")
    elif args.path.is_symlink() or args.path.exists():
        if not args.path.is_file() or args.path.is_symlink() or args.path.stat().st_size != SECTORS*512:
            parser.error("Expected a regular jOS FAT32 test image")
        check_layout(args.path.read_bytes(), args.home)
    else:
        with args.path.open("xb") as f:
            f.write(image(args.home))


if __name__ == "__main__":
    main()
