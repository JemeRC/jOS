"""A separate GPT + FAT32 disk for the jOS filesystem preview."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from storage_image import gpt_image

import root_image
import check_root as recovery
from root_image import SECTORS, START, SIZE, BASE, FAT, DATA, END, CLUSTERS


def image(home=False):
    return root_image.fat_image("jOS Home" if home else "jOS FAT32")


def check_layout(data, home=False):
    root_image.check_layout(data, "jOS Home" if home else "jOS FAT32")


def verify(data, expected, home=False, root=False):
    """Walk both directory and file chains independently from the guest."""
    if root:
        root_image.check_layout(data, root_image.ROOT_NAME)
    else:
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


SYSTEM_PROGRAMS = ("/sbin/init", "/bin/sh", "/bin/cat", "/bin/ls", "/bin/echo", "/bin/sleep")


def check_recovery(executable, disk, installed, files):
    output = disk.with_name("recovered.img")
    assert recovery.check(disk)[::2] == (0, False)
    for mode in ("root-cut-mirror", "root-cut-data"):
        disk.write_bytes(installed)
        subprocess.run([executable, str(disk), mode], check=True)
        broken = disk.read_bytes()
        assert recovery.check(disk)[0] == 4
        try:
            recovery.check(disk, disk)
        except FileExistsError:
            pass
        else:
            raise AssertionError("Recovery accepted an existing destination")
        recovery.check(disk, output)
        assert disk.read_bytes() == broken
        verify(output.read_bytes(), {**files, "/home/pending": b""}, root=True)
        subprocess.run([executable, str(output), "root-read"], check=True)
        output.unlink()

    # Ambiguous live chains, cycles, bad markers, foreign GPTs and
    # corrupt FSInfo are outside the scope of automatic recovery.
    second = FAT + root_image.TABLE*512
    for pos, value in ((second+8, 0), (FAT+8, 2), (second+4000, 0x0ffffff7),
                       (1024, 0), (BASE+512, 0)):
        damaged = bytearray(installed)
        struct.pack_into("<I", damaged, pos, value)
        if pos == FAT+8:
            struct.pack_into("<I", damaged, second+8, value)
        disk.write_bytes(damaged)
        try:
            recovery.check(disk, output)
        except ValueError:
            pass
        else:
            raise AssertionError("Accepted damaged live data")
        assert not output.exists() and disk.read_bytes() == damaged

    stale = bytearray(installed)
    struct.pack_into("<I", stale, BASE+512+488, 0)
    disk.write_bytes(stale)
    assert recovery.check(disk)[2]
    recovery.check(disk, output)
    verify(output.read_bytes(), files, root=True)
    assert disk.read_bytes() == stale
    print("Interrupted FAT32 writes recovered on separate images, ambiguous repairs refused")


def check_root(executable, disk):
    def run(mode):
        subprocess.run([executable, str(disk), "root-" + mode], check=True)

    for data in (image(), image(home=True)):
        disk.write_bytes(data)
        run("foreign")
        try:
            root_image.prepare(disk)
        except ValueError:
            pass
        else:
            raise AssertionError("Accepted a non-system image")
        assert disk.read_bytes() == data
    disk.unlink()
    root_image.prepare(disk)
    for mode in ("ambiguous", "invalid", "degraded", "fresh-ro", "partial", "write", "reuse", "read"):
        run(mode)
    before = disk.read_bytes()
    root_image.prepare(disk)
    assert disk.read_bytes() == before
    files = {path: b"jOS ELF" for path in SYSTEM_PROGRAMS}
    files["/home/note"] = b"jOS persists\n"
    verify(before, files, root=True)
    check_recovery(executable, disk, before, files)
    print("FAT32 system install, reboot, RAM overlays and recovery checks passed")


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
            check_root(str(args.path.resolve()), disk)
    elif args.path.is_symlink() or args.path.exists():
        if not args.path.is_file() or args.path.is_symlink() or args.path.stat().st_size != SECTORS*512:
            parser.error("Expected a regular jOS FAT32 test image")
        check_layout(args.path.read_bytes(), args.home)
    else:
        with args.path.open("xb") as f:
            f.write(image(args.home))


if __name__ == "__main__":
    main()
