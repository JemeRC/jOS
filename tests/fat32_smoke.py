"""Check persistence and direct ELF execution with fresh pairs of jOS instances."""
from functools import partial
from pathlib import Path
import sys
import tempfile

import fat32_image
import shell_smoke


def scenario(command, saved):
    command(b"mount /dev/vda1 /mnt")
    command(b"df", b"/dev/vda1 FAT32 " + (b"ro" if saved else b"rw"), b"KiB on /mnt")
    if not saved:
        command(b"echo denied >/dev/vda1", b"access denied")
        command(b"mkdir /mnt/docs")
        command(b"cd /mnt/docs; rmdir /mnt/DOCS; cd /", b"resource busy")
        command(b"echo persistent > /mnt/docs/test.txt")
        command(b"echo jOS >> /mnt/docs/test.txt")
        command(b"touch /mnt/trash; rm /mnt/trash; mkdir /mnt/sub; rmdir /mnt/sub")
        command(b"ls /mnt", b"docs")
        command(b"cp /bin/echo /mnt/run")
        command(b"mv /mnt/run /mnt/docs/run")
        command(b"cd /mnt/docs; umount /mnt; cd /", b"resource busy")
        command(b"rmdir /mnt/docs", b"directory not empty")
        command(b"sync; umount /mnt")
        command(b"df", b"No FAT32 volumes mounted")
        command(b"mount -r /dev/vda1 /mnt")
        command(b"df", b"FAT32 ro")
    command(b"cat /mnt/DOCS/test.txt", b"\npersistent\njOS\n")
    command(b"/mnt/docs/run disk-exec-ok", b"\ndisk-exec-ok\n")
    command(b"echo denied > /mnt/docs/test.txt", b"access denied")
    command(b"rm /mnt/docs/test.txt", b"access denied")
    prompt = b"jShell> "
    command(b"exit", b"jShell ready", prompt=prompt)
    command(b"df", b"FAT32 ro", prompt=prompt)
    command(b"sync", b"[OK] sync", prompt=prompt)
    command(b"umount /mnt", b"[OK] umount", prompt=prompt)
    command(b"df", b"No FAT32 volumes mounted", prompt=prompt)
    command(b"mount -r /dev/vda1 /mnt", b"[OK] mount", prompt=prompt)
    command(b"umount /mnt", b"[OK] umount", prompt=prompt)


def home_scenario(command, saved):
    command(b"df", b"/dev/vda1 FAT32 " + (b"ro" if saved else b"rw"), b"KiB on /home")
    command(b"echo $HOME", b"\n/home\n")
    command(b"cd; pwd; cd /", b"\n/home\n")
    command(b"cd ~; umount /home; cd /", b"resource busy")
    if not saved:
        command(b"echo keep-me > '/home/My first note.txt'")
        command(b"sync")
    command(b"cat '/home/my first note.txt'", b"\nkeep-me\n")
    command(b"ls /home", b"My first note.txt")
    command(b"cat ~/MYFIRS~1.TXT", b"\nkeep-me\n")
    if saved:
        command(b"echo denied > '/home/My first note.txt'", b"access denied")
    command(b"cd /; umount /home")
    command(b"df", b"No FAT32 volumes mounted")


def main(image, arch):
    console = partial(shell_smoke.check_console, scenario=scenario)
    with tempfile.TemporaryDirectory() as tmp:
        disk = Path(tmp) / "fat32.img"
        disk.write_bytes(fat32_image.image())
        first = None
        for saved in (False, True):
            shell_smoke.run_guest(image, arch, str(disk), saved, console)
            data = disk.read_bytes()
            if saved and first != data:
                raise RuntimeError("Read-only boot modified the FAT32 image")
            if not saved:
                first = data
            # The guest used its native /bin/echo. QEMU uses the default CPU
            # profile here, so its program comes from the primary build tree.
            elf = (Path(image).parent / "user" / arch / "echo.elf").read_bytes()
            fat32_image.verify(data, {"/docs/test.txt": b"persistent\njOS\n", "/docs/run": elf})
        console = partial(shell_smoke.check_console, scenario=home_scenario)
        disk.write_bytes(fat32_image.image(home=True))
        shell_smoke.run_guest(image, arch, str(disk), False, console)
        first = disk.read_bytes()
        fat32_image.verify(first, {"/My first note.txt": b"keep-me\n"}, home=True)
        shell_smoke.run_guest(image, arch, str(disk), True, console)
        if disk.read_bytes() != first:
            raise RuntimeError("Read-only home boot modified the FAT32 image")
    print(f"FAT32 persistence, disk ELF and automatic /home passed on {arch}")


if __name__ == "__main__":
    main(*sys.argv[1:])
