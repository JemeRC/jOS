"""Boot normal jOS on a disposable disk. Check the actual installed ELF files."""
from functools import partial
from pathlib import Path
import re
import sys
import tempfile

import fat32_image
import root_image
import shell_smoke


def scenario(command, saved):
    command(b"df", b"/dev/vda1 FAT32 " + (b"ro" if saved else b"rw"), b"KiB on /\n")
    command(b"echo $HOME", b"\n/home\n")
    command(b"cd; pwd; cd /", b"\n/home\n")
    command(b"umount /", b"access denied")
    command(b"ls /sbin", b"init")
    if not re.search(rb"(?m)^ +1 +\S+ +\d+ +init$", command(b"ps")):
        raise RuntimeError("PID 1 does not belong to init")
    if not saved:
        command(b"echo keep-me > '/home/My first note.txt'")
        command(b"echo config > /etc/config")
        command(b"echo log > /var/log")
    else:
        command(b"echo denied > /etc/config", b"access denied")
        if b"transient" in command(b"ls /tmp"):
            raise RuntimeError("Temporary files persisted")
    command(b"cat '/home/my first note.txt'", b"\nkeep-me\n")
    command(b"cat /etc/config", b"\nconfig\n")
    command(b"cat /var/log", b"\nlog\n")
    command(b"echo ram > /TMP/transient")
    command(b"cat /tmp/transient", b"\nram\n")
    command(b"sync")
    prompt = b"jShell> "
    command(b"exit", b"/bin/sh exited (status 0)", b"jShell ready", prompt=prompt)
    command(b"run missing", b"Cannot start /bin/missing", prompt=prompt)
    command(b"run echo from recovery", b"\nfrom recovery\n", prompt=prompt)
    command(b"run /bin/ls /sbin", b"init", prompt=prompt)
    command(b"usershell", b"jOS user shell")
    command(b"exit", b"/bin/sh exited (status 0)", prompt=prompt)


def main(image, arch):
    console = partial(shell_smoke.check_console, scenario=scenario, system=True)
    programs = Path(image).parent / "user" / arch
    expected = {path: (programs / (Path(path).name + ".elf")).read_bytes()
                for path in fat32_image.SYSTEM_PROGRAMS}
    expected.update({"/home/My first note.txt": b"keep-me\n",
                     "/etc/config": b"config\n", "/var/log": b"log\n"})
    with tempfile.TemporaryDirectory() as tmp:
        disk = Path(tmp) / "system.img"
        root_image.prepare(disk)
        shell_smoke.run_guest(image, arch, str(disk), False, console)
        first = disk.read_bytes()
        fat32_image.verify(first, expected, root=True)
        root_image.prepare(disk)
        shell_smoke.run_guest(image, arch, str(disk), True, console)
        if disk.read_bytes() != first:
            raise RuntimeError("Read-only boot modified the root disk")

        # On the fresh fixture, /bin and its six or fewer children each
        # fit in the first directory sector. Rename sh without losing its chain.
        damaged = bytearray(first)

        def entry(offset, name):
            return next(i for i in range(offset, offset+512, 32)
                        if damaged[i:i+11] == name.ljust(11, b" "))

        directory = entry(root_image.DATA, b"BIN")
        cluster = (int.from_bytes(damaged[directory+20:directory+22], "little") << 16 |
                   int.from_bytes(damaged[directory+26:directory+28], "little"))
        slot = entry(root_image.DATA + (cluster-2)*512, b"SH")
        damaged[slot:slot+2] = b"XX"
        for data, reason in ((damaged, b"init: cannot start /bin/sh"),
                             (root_image.fat_image(root_image.ROOT_NAME),
                              b"Cannot start /sbin/init")):
            disk.write_bytes(data)
            recovery = partial(shell_smoke.check_console, recovery=reason)
            shell_smoke.run_guest(image, arch, str(disk), False, recovery)
            if disk.read_bytes() != data:
                raise RuntimeError("Recovery modified the root disk")
    print(f"Normal boot, persistent system files and jShell recovery passed on {arch}")


if __name__ == "__main__":
    main(*sys.argv[1:])
