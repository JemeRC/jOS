"""Boot normal jOS on a disposable disk. Check the actual installed ELF files."""
from functools import partial
from pathlib import Path
import re
import sys
import tempfile

import compat
import ext2_test
import fat32_image
import root_image
import shell_smoke


def scenario(command, saved):
    command(b"ls /proc", b"cpuinfo", b"meminfo", b"tasks", b"uptime", b"compat", b"mounts")
    command(b"cat /proc/cpuinfo", b"Architecture", b"User FP")
    command(b"cat /proc/meminfo", b"MemTotal", b"MemFree")
    command(b"cat /proc/uptime", b" ms")
    command(b"cat /proc/tasks", b"PID PPID STATE", b"init")
    command(b"cat /proc/compat", b"Linux ELF64 static subset", b"Android DEX/APK detect only")
    command(b"echo denied > /proc/compat", b"access denied")
    mounts = command(b"df", b"FAT32 " + (b"ro" if saved else b"rw"), b"KiB on /\n")
    # MMIO and PCI enumeration need not assign the root the same letter.
    partition = b"/dev/vdb1" if b"/dev/vda1 FAT32" in mounts else b"/dev/vda1"
    command(b"mount " + partition + b" /mnt")
    command(b"cat /proc/mounts", partition + b" /mnt")
    command(b"df", partition + b" ext2 ro", b"KiB on /mnt\n")
    command(b"file /mnt/mobile.bin", b"Android APK package")
    command(b"/mnt/mobile.bin", b"Android runtime unavailable")
    command(b"file /mnt/apple.bin", b"iOS IPA package")
    command(b"/mnt/apple.bin", b"iOS runtime unavailable")
    command(b"file /mnt/plain.apk", b"ZIP archive")
    command(b"cat /mnt/docs/Message.txt", b"\nhello ext2\n")
    command(b"echo denied > /mnt/docs/Message.txt", b"access denied")
    if not saved:
        command(b"mkdir '/home/My Documents'")
        command(b"cp /mnt/docs/Message.txt /mnt/large.bin '/home/My Documents'")
        command(b"cp /mnt/docs/Message.txt '/home/My Documents'", b"already exists")
        command(b"cat '/home/My Documents/Message.txt'", b"\nhello ext2\n")
        command(b"rm '/home/My Documents/Message.txt'")
        command(b"cp /mnt/docs/Message.txt '/home/My Documents/ReadMe.TxT'")
    command(b"umount /mnt")
    command(b"cat '/home/my documents/readme.txt'", b"\nhello ext2\n")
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
    expected["/home/My Documents/ReadMe.TxT"] = ext2_test.NOTE
    expected["/home/My Documents/large.bin"] = ext2_test.contents(1024)
    with tempfile.TemporaryDirectory() as tmp:
        raw = Path(tmp) / "volume"
        # Exercise seek-based file identification beyond the first 4096 bytes.
        raw.write_bytes(ext2_test.fixture(1024, [
            (b"mobile.bin", compat.archive("AndroidManifest.xml", "classes.dex")),
            (b"apple.bin", compat.archive("Payload/Demo.app/Info.plist")),
            (b"plain.apk", compat.archive("ordinary.txt")),
        ]))
        data_disk = Path(tmp) / "linux.img"
        ext2_test.wrapper.wrap(raw, data_disk)
        original = data_disk.read_bytes()
        disk = Path(tmp) / "system.img"
        root_image.prepare(disk)
        shell_smoke.run_guest(image, arch, str(disk), False, console, data_disk)
        first = disk.read_bytes()
        fat32_image.verify(first, expected, root=True)
        root_image.prepare(disk)
        shell_smoke.run_guest(image, arch, str(disk), True, console, data_disk)
        if data_disk.read_bytes() != original:
            raise RuntimeError("The secondary disk changed")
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
