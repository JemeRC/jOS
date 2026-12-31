"""Independent ext2 fixtures plus an optional check with e2fsprogs."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ext2_image as wrapper

SIZE = 8*1024*1024
NOTE = b"hello ext2\n"


def contents(bs):
    return bytes((i*13+i//bs) & 255 for i in range(15*bs+31))


def fixture(bs, extra_files=()):
    # Minimal reader fixtures, not a general formatter. Include a second
    # block group at 1 KiB and both historical directory encodings.
    raw = bytearray(SIZE)
    first = int(bs == 1024)
    groups = 2 if first else 1
    per = SIZE//bs//groups
    log = {1024: 0, 2048: 1, 4096: 2}[bs]

    def put(at, fmt, *values):
        struct.pack_into("<"+fmt, raw, at, *values)

    put(1024, "11I", 64*groups, SIZE//bs, 0, SIZE//bs-100, 40, first, log, log, per, per, 64)
    put(1024+56, "HH", 0xef53, 1)
    put(1024+76, "I", 1)
    put(1024+84, "IH", 11, 128)
    put(1024+96, "II", 0 if bs == 2048 else 2, 3)
    for i in range(groups):
        start = first+i*per
        put((first+1)*bs+i*32, "III", start+2, start+3, start+4)
        raw[(start+2)*bs:(start+2)*bs+12] = b"\xff"*12
        raw[(start+3)*bs:(start+3)*bs+2] = b"\xff\xff"

    def inode(number, mode, size, blocks):
        group, index = divmod(number-1, 64)
        at = (first+group*per+4)*bs+index*128
        put(at, "H", mode)
        put(at+4, "I", size & 0xffffffff)
        put(at+26, "H", 1)
        put(at+108, "I", size >> 32)
        put(at+40, "I"*len(blocks), *blocks)

    def directory(block, entries):
        at = block*bs
        for i, (ino, name, kind) in enumerate(entries):
            n = len(name)
            length = (block+1)*bs-at if i+1 == len(entries) else (n+11) & ~3
            put(at, "IHBB", ino, length, n, 0 if bs == 2048 else kind)
            raw[at+8:at+8+n] = name
            at += length

    note = 65 if first else 12
    inode(2, 0o40755, bs, [32])
    inode(11, 0o40755, bs, [33])
    files = [(2,b".",2),(2,b"..",2),(11,b"docs",2),(13,b"large.bin",1),
             (14,b"sparse",1),(15,b"link",7)]
    start = 68
    for number, (name, data) in enumerate(extra_files, 16):
        count = (len(data)+bs-1)//bs
        if number > 24 or start+count > 96 or count > 12:
            raise ValueError("Extra files exceed the fixture's direct blocks")
        raw[(first+3)*bs+(number-1)//8] |= 1 << ((number-1)%8)
        inode(number, 0o100644, len(data), list(range(start, start+count)))
        raw[start*bs:start*bs+len(data)] = data
        start += count
        files.append((number, name, 1))
    directory(32, files)
    directory(33, [(11,b".",2),(2,b"..",2),(note,b"Message.txt",1)])
    block = 34+(groups-1)*per
    inode(note, 0o100644, len(NOTE), [block])
    raw[block*bs:block*bs+len(NOTE)] = NOTE
    data = contents(bs)
    inode(13, 0o100644, len(data), list(range(40,52))+[36])
    put(36*bs, "4I", 52,53,54,55)
    raw[40*bs:40*bs+len(data)] = data
    width = bs//4
    inode(14, 0o100644, (12+width+width*width)*bs+1, [0]*13+[60,63])
    for i in (60,61,63,64,65):
        put(i*bs, "I", i+1)
    raw[62*bs], raw[66*bs] = ord("D"), ord("T")
    inode(15, 0o120777, 4, [])
    return raw


def check(exe):
    mke2fs = shutil.which("mke2fs")
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        source = base / "tree"
        (source / "docs").mkdir(parents=True)
        (source / "docs/Message.txt").write_bytes(NOTE)
        for bs in (1024, 2048, 4096):
            def run(volume, label):
                disk = base / f"{label}-{bs}.img"
                wrapper.wrap(volume, disk)
                subprocess.run([exe, disk, str(bs), label], check=True)

            raw = base / "volume"
            raw.write_bytes(fixture(bs))
            run(raw, "fixture")
            if mke2fs:
                (source / "large.bin").write_bytes(contents(bs))
                raw.unlink()
                subprocess.run([mke2fs, "-q", "-t", "ext2", "-b", str(bs), "-I", "256",
                                "-O", "none,filetype,sparse_super,large_file", "-d", source,
                                "-F", raw, str(SIZE//bs)], check=True)
                run(raw, "mke2fs")
    print("ext2 read-only tests passed (1/2/4 KiB, sparse files, indirection, damaged metadata)")
    print("mke2fs interoperability passed" if mke2fs else "mke2fs unavailable, external image check skipped")


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
