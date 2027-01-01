"""Require a real high-offset kernel segment and a multi-transfer BIOS stage."""

from functools import partial
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import shell_smoke
import boot_image
import root_image

MIB = 1024 * 1024


def large_kernel(source, output, relocate):
    # Move the executable bytes, then erase their old location. Merely appending
    # a trailer would not prove the loader could reach a distant file offset.
    buf = bytearray(source.read_bytes())
    phoff = struct.unpack_from("<Q", buf, 32)[0]
    entsize, count = struct.unpack_from("<HH", buf, 54)
    loads = [i for i in range(phoff, phoff + entsize * count, entsize)
             if struct.unpack_from("<I", buf, i)[0] == 1]
    code = next(i for i in loads if struct.unpack_from("<I", buf, i + 4)[0] & 1)
    old, _, _, size, _, align = struct.unpack_from("<6Q", buf, code + 8)
    gap = max(34 * MIB, (len(buf) + MIB - 1) // MIB * MIB)
    if align > 1:
        gap = (gap + align - 1) // align * align
    code_bytes = bytes(buf[old:old + size])
    buf[old:old + size] = bytes(size)
    struct.pack_into("<Q", buf, code + 8, old + gap)
    # Put more than 7 MiB of real file-backed data in the last load.
    # On virt, extend BSS across both the disk and the preferred RAMFB address.
    last = loads[-1]
    if last == code:
        raise ValueError("Expected separate jOS text and data segments")
    data, _, _, filesz, memsz, align = struct.unpack_from("<6Q", buf, last + 8)
    align = max(align, 1)
    target = old + gap + size
    target += (data - target) % align
    struct.pack_into("<Q", buf, last + 8, target)
    struct.pack_into("<QQ", buf, last + 32, filesz + 7 * MIB,
                     memsz + (100 if relocate else 7) * MIB)
    with output.open("wb") as f:
        f.write(buf)
        f.seek(old + gap)
        f.write(code_bytes)
        f.seek(target)
        f.write(buf[data:data + filesz])
        f.truncate(target + filesz + 7 * MIB)


def large_stage(build, work):
    # Place the actual C loader above 64 KiB. It must execute to reach the prompt.
    bios = Path("src/boot/bios")
    script = work / "link.ld"
    script.write_text((bios / "linker.ld").read_text().replace(".text :", ".text 0x18000 :"))
    first, second = work / "stage1.bin", work / "stage2.bin"
    subprocess.run(["ld.lld", "-m", "elf_i386", "--oformat=binary", "-T", script,
                    build / "bios_entry.o", build / "bios_loader.o", "-o", second], check=True)
    count = (second.stat().st_size + 511) // 512
    if count <= 129:
        raise RuntimeError("Stage fixture must exercise three BIOS reads")
    subprocess.run(["nasm", "-f", "bin", "-D", f"STAGE2_SECTORS={count}",
                    bios / "stage1.asm", "-o", first], check=True)
    print(f"BIOS test stage 2 spans {count} sectors", flush=True)
    return first, second


def scenario(command, saved):
    command(b"ls /bin", b"sh", b"cat", b"echo")
    command(b"exit", b"jShell ready", prompt=b"jShell> ")


def run(directory, arch, *firmware):
    build = Path(directory).resolve()
    suffix = {"x86_64": "", "aarch64": "_AA64", "riscv64": "_RISCV64"}[arch]
    virt = arch != "x86_64" and not firmware
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        kernel, image, disk = work / "test.elf", work / "boot.img", work / "root.img"
        large_kernel(build / f"KRNL64{suffix}.ELF", kernel, virt)
        if firmware:
            binary = "BOOTX64.EFI" if arch == "x86_64" else "BOOTAA64.EFI"
            boot_image.build(image, kernel, efi=build / binary)
            old = "disk_efi.img" if arch == "x86_64" else "disk_efi_aa64.img"
            args = [arg.replace(str(Path(directory) / old), str(image)) for arg in firmware]
            if not any(str(image) in arg for arg in args):
                raise RuntimeError("Missing test image in firmware arguments")
        elif virt:
            boot_image.build(image, kernel)
            name = "stage2_aa64.elf" if arch == "aarch64" else "stage2_riscv64.elf"
            (work / name).symlink_to(build / name)
            args = None
        else:
            boot_image.build(image, kernel, bios=large_stage(build, work))
            # No IDE disk at all. SeaBIOS must read the same VirtIO disk from
            # both stages. The separate root remains a disposable test image.
            args = ["qemu-system-x86_64", "-m", "256", "-net", "none",
                    "-drive", f"if=none,id=boot,file={image},format=raw,snapshot=on",
                    "-device", "virtio-blk-pci,drive=boot,bootindex=1"]
        root_image.prepare(disk)
        console = partial(shell_smoke.check_console, scenario=scenario, system=True)
        shell_smoke.run_guest(str(image), arch, disk, False, console, firmware_vm=args)
        mode = "UEFI" if firmware else "virt" if virt else "BIOS VirtIO"
        print(f"Large kernel boot passed on {arch} {mode} ({kernel.stat().st_size} bytes)")


if __name__ == "__main__":
    run(*sys.argv[1:])
