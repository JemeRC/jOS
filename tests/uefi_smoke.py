"""Install through UEFI and read the same system disk via another boot path."""
from functools import partial
from pathlib import Path
import sys
import tempfile

import fat32_image
import root_image
import shell_smoke


def scenario(command, saved):
    command(b"ls /bin", b"sh", b"cat", b"echo")
    if not saved:
        command(b"echo installed-by-uefi > /home/firmware.txt")
        command(b"sync")
    command(b"cat /home/firmware.txt", b"\ninstalled-by-uefi\n")
    command(b"exit", b"/bin/sh exited (status 0)", b"jShell ready", prompt=b"jShell> ")


def main(image, arch, *firmware_vm):
    if not firmware_vm or firmware_vm[0] != "qemu-system-" + arch:
        raise ValueError(f"Missing UEFI launcher for {arch}")
    console = partial(shell_smoke.check_console, scenario=scenario, system=True)
    programs = Path(image).parent / "user" / arch
    expected = {path: (programs / (Path(path).name + ".elf")).read_bytes()
                for path in fat32_image.SYSTEM_PROGRAMS}
    expected["/home/firmware.txt"] = b"installed-by-uefi\n"
    with tempfile.TemporaryDirectory() as work:
        disk = Path(work) / "system.img"
        root_image.prepare(disk)
        shell_smoke.run_guest(image, arch, disk, False, console, firmware_vm=firmware_vm)
        installed = disk.read_bytes()
        fat32_image.verify(installed, expected, root=True)
        shell_smoke.run_guest(image, arch, disk, True, console)
        if disk.read_bytes() != installed:
            raise RuntimeError("Read-only restart changed the installed volume")
    print(f"UEFI install and alternate boot passed on {arch}")


if __name__ == "__main__":
    main(*sys.argv[1:])
