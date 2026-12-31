"""Inspect a stopped jOS root image and optionally recover a separate copy.

Only the fixed GPT layout produced by root_image.py is supported. Both FAT
copies must describe the same reachable chains. Never guess which live
chain is newer, follow a damaged pointer or overwrite an existing image.
"""
import argparse
from pathlib import Path
import struct
import sys

import root_image as layout

SECTOR = layout.SECTOR
LIMIT = layout.CLUSTERS + 2
MASK = 0x0FFFFFFF
EOC = 0x0FFFFFF8
TABLES = (layout.FAT, layout.FAT + layout.TABLE * SECTOR)
INFOS = (layout.BASE + SECTOR, layout.BASE + 7 * SECTOR)


def inspect(data):
    layout.check_geometry(data, layout.ROOT_NAME)
    tables = [struct.unpack_from(f"<{LIMIT}I", data, start) for start in TABLES]
    a, b = tables
    if a[:2] != b[:2] or a[0] != 0x0FFFFFF8 or a[1] != 0xFFFFFFFF:
        raise ValueError("Damaged FAT header or dirty volume flags")
    padding = [data[start + LIMIT*4:start + layout.TABLE*SECTOR] for start in TABLES]
    if padding[0] != padding[1]:
        raise ValueError("Unexpected difference in unused FAT sectors")

    used = set()

    def chain(cluster):
        while True:
            if not 2 <= cluster < LIMIT or cluster in used:
                raise ValueError(f"Invalid, cyclic or shared cluster {cluster}")
            if a[cluster] != b[cluster]:
                raise ValueError(f"Mirrors disagree on live cluster {cluster}")
            used.add(cluster)
            yield cluster
            cluster = a[cluster] & MASK
            if cluster >= EOC:
                return

    pending = [(2, 0)]
    while pending:
        first, parent = pending.pop()
        end = False
        for cluster in chain(first):
            if end:
                continue  # Still claim the remainder of this directory chain.
            base = layout.DATA + (cluster-2)*SECTOR
            for offset in range(base, base+SECTOR, 32):
                entry = data[offset:offset+32]
                if not entry[0]:
                    end = True
                    break
                attr = entry[11]
                if entry[0] == 0xE5 or attr == 0x0F:
                    continue
                target = ((int.from_bytes(entry[20:22], "little") << 16) |
                          int.from_bytes(entry[26:28], "little")) & MASK
                size = int.from_bytes(entry[28:32], "little")
                if entry[0] == 46:
                    expected = {b".          ": first, b"..         ": parent}
                    if expected.get(bytes(entry[:11])) != target or not attr & 16 or size:
                        raise ValueError("Invalid directory parent or self link")
                elif attr & 8:
                    if target or size or attr & 16:
                        raise ValueError("Invalid volume label")
                elif attr & 16:
                    if size:
                        raise ValueError("Invalid directory size")
                    pending.append((target, first if first != 2 else 0))
                else:
                    count = sum(1 for _ in chain(target)) if target else 0
                    if count != (size+SECTOR-1)//SECTOR:
                        raise ValueError("File size disagrees with its chain")

    # Recover only allocations outside every reachable chain. Even here,
    # preserve bad clusters and refuse a link that re-enters the live tree.
    orphans = []
    for cluster in range(2, LIMIT):
        if cluster in used:
            continue
        if (a[cluster] ^ b[cluster]) & ~MASK:
            raise ValueError("Reserved FAT bits disagree")
        links = (a[cluster] & MASK, b[cluster] & MASK)
        for link in links:
            if link and link < EOC and (not 2 <= link < LIMIT or link in used):
                raise ValueError(f"Unsafe orphan link at cluster {cluster}")
        if any(links):
            orphans.append(cluster)
    free = layout.CLUSTERS - len(used)
    stale = False
    for start in INFOS:
        signatures = tuple(struct.unpack_from("<I", data, start+i)[0] for i in (0,484,508))
        if signatures != (0x41615252, 0x61417272, 0xAA550000):
            raise ValueError("Damaged FSInfo signatures")
        recorded, hint = struct.unpack_from("<II", data, start+488)
        stale |= recorded != free or (hint != 0xFFFFFFFF and
                                      (not 2 <= hint < LIMIT or hint in used))
    return orphans, free, stale


def check(source, output=None):
    if source.is_symlink() or not source.is_file() or source.stat().st_size != layout.SECTORS*SECTOR:
        raise ValueError("Expected a regular 37 MiB jOS system image")
    data = bytearray(source.read_bytes())
    orphans, free, stale = inspect(data)
    if output is not None:
        for start in TABLES:
            for cluster in orphans:
                pos = start + 4*cluster
                data[pos:pos+3] = bytes(3)
                data[pos+3] &= 0xF0
        for start in INFOS:
            struct.pack_into("<II", data, start+488, free, 0xFFFFFFFF)
        layout.check_layout(data, layout.ROOT_NAME)
        if inspect(data) != ([], free, False):
            raise ValueError("Recovered image did not pass verification")
        with output.open("xb") as stream:
            stream.write(data)
    return len(orphans), free, stale


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--recover-to", type=Path, metavar="NEW_IMAGE")
    args = parser.parse_args()
    try:
        count, free, stale = check(args.source, args.recover_to)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Source has {count} unreferenced clusters, {free} free after recovery, "
          f"FSInfo {'stale' if stale else 'consistent'}")
    if args.recover_to:
        print(f"Verified copy written to {args.recover_to}")
    return int(not args.recover_to and (count or stale))


if __name__ == "__main__":
    sys.exit(main())
