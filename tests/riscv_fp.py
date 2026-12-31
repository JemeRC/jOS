"""Check the RV64 ABI of boot code and every native user ELF before QEMU."""
from pathlib import Path
import struct
import sys


def check(path, profile):
    with path.open("rb") as stream:
        header = stream.read(64)
    if (len(header) != 64 or header[:6] != b"\x7fELF\x02\x01"
            or struct.unpack_from("<H", header, 18)[0] != 243):
        raise ValueError(f"{path} is not a little-endian RISC-V ELF64")
    flags = struct.unpack_from("<I", header, 48)[0]
    actual = ("soft", "single", "hard", "quad")[(flags >> 1) & 3]
    if actual != profile or flags & 8:
        raise ValueError(f"{path} has e_flags={flags:#x}, expected {profile}")


def main(build, maximum):
    check(build / "stage2_riscv64.elf", "soft")
    check(build / "KRNL64_RISCV64.ELF", "soft")
    profiles = ["soft", "single", "hard"]
    for mode in profiles[:profiles.index(maximum) + 1]:
        root = build if mode == maximum else build / mode
        for program in ("hello", "init", "echo", "ls", "cat", "sleep", "sh", "abi_probe"):
            check(root / "user" / "riscv64" / (program + ".elf"), mode)
        print(f"RV64 {mode} user ABI passed")


if __name__ == "__main__":
    main(Path(sys.argv[1]), sys.argv[2])
