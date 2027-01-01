"""Build a sparse FAT32 boot volume, keeping the previous image on failure."""

import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile

MIB = 1024 * 1024
STAGE_LBA = 8  # Leave the BPB, FSInfo and their backups intact.


def install_bios(image, stage1, stage2):
    if len(stage1) != 512 or stage1[510:] != b"\x55\xaa":
        raise ValueError("Invalid BIOS boot sector")
    with image.open("r+b") as disk:
        sector = disk.read(512)
        reserved = struct.unpack_from("<H", sector, 14)[0]
        if not stage2 or len(stage2) > (reserved - STAGE_LBA) * 512:
            raise ValueError("Stage 2 exceeds the reserved FAT32 area")
        # Preserve mkfs.fat's BPB, including the actual aligned reservation.
        vbr = stage1[:3] + sector[3:90] + stage1[90:]
        for lba in (0, 6):
            disk.seek(lba * 512)
            disk.write(vbr)
        disk.seek(STAGE_LBA * 512)
        disk.write(stage2)


def build(output, kernel, bios=None, efi=None):
    stage2 = bios[1].read_bytes() if bios else b""
    reserved = max(32, STAGE_LBA + (len(stage2) + 511) // 512)
    # Allow for both FAT copies, reserved area and cluster rounding.
    payload = kernel.stat().st_size + (efi.stat().st_size if efi else 0)
    mib = max(64, (payload + payload // 32 + MIB - 1) // MIB + 2)
    # Both direct machines use 2 GiB and place the volume at RAM + 64 MiB.
    if not bios and not efi and mib > 2048 - 64:
        raise ValueError("Boot image does not fit in the configured virt RAM")
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        image = Path(tmp) / "boot.img"
        with image.open("wb") as disk:
            disk.truncate(mib * MIB)
        subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-R", str(reserved),
                        "-b", "6", image], check=True, stdout=subprocess.DEVNULL)
        if bios:
            install_bios(image, bios[0].read_bytes(), stage2)
        if efi:
            for directory in ("::/EFI", "::/EFI/BOOT"):
                subprocess.run(["mmd", "-i", image, directory], check=True)
            subprocess.run(["mcopy", "-i", image, efi, "::/EFI/BOOT/" + efi.name], check=True)
        subprocess.run(["mcopy", "-i", image, kernel, "::/KRNL64.ELF"], check=True)
        os.replace(image, output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("kernel", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--bios", nargs=2, type=Path, metavar=("VBR", "STAGE2"))
    mode.add_argument("--efi", type=Path)
    build(**vars(parser.parse_args()))
