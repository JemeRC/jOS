"""Generate a small, deterministic raw image for the jOS storage tests."""
import argparse
import struct
import subprocess
import tempfile
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from root_image import gpt_image

SECTOR = 512
SECTORS = 4096
START = 2048
OFFSET = START * SECTOR
SCRATCH_TYPE = bytes.fromhex("4a4f5354455354418053435241544348")
MARKER = b"jOS sector one\n"
REPLACEMENT = b"jOS saved data\n"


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
