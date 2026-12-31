"""Wrap an existing raw ext2 volume in a new partitioned disk for jOS."""
import argparse
from pathlib import Path
import shutil
import struct

START = 2048


def wrap(source, destination):
    if not source.is_file():
        raise ValueError("Expected a regular ext2 image file")
    size = source.stat().st_size
    sectors = size // 512
    if size < 2048 or size % 512 or sectors > 0xffffffff - START:
        raise ValueError("Expected a sector-aligned image within the MBR size limit")
    with source.open("rb") as src:
        src.seek(1024+56)
        if src.read(2) != b"\x53\xef":
            raise ValueError("Missing ext superblock")
        src.seek(0)
        mbr = bytearray(512)
        struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\x00\x02\x00", 0x83,
                         b"\xfe\xff\xff", START, sectors)
        mbr[510:] = b"\x55\xaa"
        with destination.open("xb") as dst:
            dst.write(mbr)
            dst.seek(START*512)
            shutil.copyfileobj(src, dst)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("volume", type=Path)
    parser.add_argument("disk", type=Path)
    args = parser.parse_args()
    try:
        wrap(args.volume, args.disk)
    except (OSError, ValueError) as error:
        parser.error(str(error))
