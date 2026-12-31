"""Run the common serial suite on x86-64 BIOS, AArch64 virt or RV64 virt."""

import os
import re
import selectors
import shlex
import subprocess
import sys
import time
import tempfile

import storage_image


def check_console(vm, arch="x86_64", verify_saved=False, scenario=None,
                  system=False, recovery=None):
    with selectors.DefaultSelector() as selector:
        selector.register(vm.stdout, selectors.EVENT_READ)

        def expect(prompt, *markers):
            data = bytearray()
            deadline = time.monotonic() + 60
            while prompt not in data:
                if not selector.select(max(0, deadline - time.monotonic())):
                    raise TimeoutError(f"Timed out waiting for {prompt!r}")
                chunk = os.read(vm.stdout.fileno(), 4096)
                if not chunk:
                    raise RuntimeError("QEMU stopped before reaching the prompt")
                sys.stdout.buffer.write(chunk)
                sys.stdout.buffer.flush()
                data.extend(chunk.replace(b"\r", b""))
                if prompt.startswith(b"jOS:") and data.endswith(b"jShell> "):
                    raise RuntimeError("Entered recovery instead of the user shell")
                if time.monotonic() > deadline:
                    raise TimeoutError(f"Timed out waiting for {prompt!r}")
            # Some serial backends forward SGR sequences, others strip them.
            data = re.sub(rb"\x1b\[[0-9;]*m", b"", data)
            for marker in markers:
                if marker not in data:
                    raise RuntimeError(f"Missing console output {marker!r}")

            return bytes(data)

        def command(line, *markers, prompt=b"jOS:/$ "):
            vm.stdin.write(line + b"\n")
            vm.stdin.flush()
            return expect(prompt, *markers)

        if recovery:
            expect(b"jShell> ", recovery, b"jShell ready")
            command(b"uname", b"preemptive kernel shell", prompt=b"jShell> ")
            command(b"usershell", b"Trying embedded shell", b"jOS user shell")
            command(b"exit", b"/bin/sh exited (status 0)", prompt=b"jShell> ")
            return
        if system:
            boot = expect(b"jOS:/$ ", b"Mounted FAT32 root", b"jOS user shell (/bin/sh)")
            if b"smoke test passed" in boot or b"process isolation passed" in boot:
                raise RuntimeError("Debug diagnostics ran during normal boot")
            if (b"Installing jOS" in boot) == verify_saved:
                raise RuntimeError("Unexpected system installation state")
            scenario(command, verify_saved)
            return

        boot = expect(b"jOS:/$ ", b"CWD smoke test passed", b"Descriptor smoke test passed",
                      b"Alpha V user heap and pipe tests passed", b"ELF64 smoke test passed",
                      b"jOS user shell (/bin/sh)")
        maximum = os.environ.get("USER_FP", "hard")
        if arch != "riscv64" and maximum == "single":
            maximum = "hard"
        hardware = os.environ.get("JOS_RV_FP", "hard") if arch == "riscv64" else "hard"
        profiles = ["soft", "single", "hard"]
        profile = profiles[min(profiles.index(maximum), profiles.index(hardware))]
        label = {"hard": b"Hard", "single": b"Mixed", "soft": b"Soft"}[profile]
        if label + b"-float process isolation passed" not in boot:
            raise RuntimeError(f"Missing {profile} FP boot test")
        context = {"hard": b"double", "single": b"single", "soft": b"off"}[hardware]
        command(b"cpuinfo", b"Architecture: " + arch.encode(), b"Hardware: fp32=",
                b"FP context: " + context, b"User FP: " + profile.encode())
        if scenario:
            scenario(command, verify_saved)
            return
        command(b"cat /dev/devices", b"ram0 driver=ramdisk", b"virtio-blk driver=virtio-blk",
                b"pci " if arch == "x86_64" else b"mmio ")
        command(b"cat /dev/kmsg | cat", b"[block] RAM block smoke test passed",
                b"VirtIO disks=1", b"[vfs] [OK] VFS smoke test passed",
                b"vda: GPT, partitions=1", b"Seekable devfs smoke test passed")
        command(b"ls /dev", b"ram0", b"vda1")
        command(b"echo denied >/dev/vda", b"access denied")
        if verify_saved:
            command(b"cat /dev/vda1", storage_image.REPLACEMENT, b"jOS sector two")
            command(b"echo denied >/dev/vda1", b"access denied")
            return
        command(b"cat /dev/vda1", storage_image.MARKER, b"jOS sector two")
        command(b"echo jOS saved data >/dev/vda1")
        command(b"echo $?", b"\n0\n")
        command(b"cat /dev/vda1", storage_image.REPLACEMENT, b"jOS sector two")
        command(b"help", b"builtins: help pid exit cd pwd")
        command(b"ls /bin", *(p + b"  (" for p in (b"sh", b"hello", b"echo", b"cat", b"ls", b"sleep")))
        command(b"file /dev/console", b"invalid argument")
        command(b"file /bin/sh", b"ELF64 " + arch.encode())
        pe_cpu = b"aarch64" if arch == "aarch64" else b"x86_64"
        command(b"file /bin/probe.exe", b"PE32+ " + pe_cpu)
        command(b"linux /bin/probe.exe", b"Linux mode requires ELF64")
        if arch == "riscv64":
            command(b"probe.exe", b"architecture mismatch")
        else:
            command(b"probe.exe", b"\nWindows PE32+ probe passed\n")
            command(b"echo $?", b"\n0\n")
            command(b"cp /bin/probe.exe win; ./win | cat", b"\nWindows PE32+ probe passed\n")
            command(b"echo across | ./win --copy | cat", b"\nacross\n")
            command(b"./win --copy </bin/echo >copy; ./copy binary", b"\nbinary\n")
            command(b"rm win copy")
        command(b"cp /bin/echo native.exe; ./native.exe native", b"\nnative\n")
        command(b"rm native.exe")
        command(b"linux", b"invalid argument")
        command(b"linux /bin/abi-probe", b"\nLinux ABI probe passed\n")
        command(b"echo $?", b"\n0\n")
        command(b"linux abi-probe | cat", b"\nLinux ABI probe passed\n")
        command(b"echo hello jOS", b"\nhello jOS\n")
        command(b"sh -c 'cd /bin; pwd'", b"\n/bin\n")
        command(b"sh -c 'cd /missing'", b"not found", b"exit status 1")
        command(b"cat /", b"cat: error reading /", b"exit status 1")
        command(b"echo" + b" x" * 16, b"too many arguments")
        demo = b"jOS:/demo$ "
        command(b"mkdir demo/; cd demo; pwd", b"\n/demo\n", prompt=demo)
        command(b"touch 'two words'; ls", b"two words  (0 B)", prompt=demo)
        command(b"cd /; cd -", b"\n/demo\n", prompt=demo)
        command(b"cd missing/..", b"not found", prompt=demo)
        command(b"cd /dev/null", b"not a directory", prompt=demo)
        command(b"rmdir /demo", b"resource busy", prompt=demo)
        command(b"cp /bin/echo copy; mv copy run; ./run 'a;b'", b"\na;b\n", prompt=demo)
        command(b"cp /bin/hello run", b"already exists", prompt=demo)
        command(b"mv run 'two words'", b"already exists", prompt=demo)
        command(b"mkdir src dst; echo first > src/a; echo last > 'src/two words'", prompt=demo)
        command(b"cp src/a 'src/two words' dst/; cat 'dst/two words'", b"\nlast\n", prompt=demo)
        command(b"echo changed > src/a; cp src/a dst", b"already exists", prompt=demo)
        command(b"cat dst/a", b"\nfirst\n", prompt=demo)
        command(b"cp src/a src/a run", b"not a directory", prompt=demo)
        command(b"cp src/a missing/", b"not found", prompt=demo)
        command(b"rm src/a 'src/two words'; mv dst/a 'dst/two words' src", prompt=demo)
        command(b"cat src/a; cat 'src/two words'", b"\nfirst\n", b"\nlast\n", prompt=demo)
        command(b"rm src/a 'src/two words'; rmdir src dst", prompt=demo)
        command(b'export WHO="two words"; echo "$WHO $PWD"', b"\ntwo words /demo\n", prompt=demo)
        command(b"export PATH=/demo:/bin; run found", b"\nfound\n", prompt=demo)
        command(b"rm run 'two words'; cd ..; rmdir demo")
        command(b"echo first>msg; echo second >>msg; cat <msg", b"\nfirst\nsecond\n")
        command(b'echo "a|b < c > d"|cat|cat >"two words"; cat "two words"', b"\na|b < c > d\n")
        command(b"pwd >msg; cat msg", b"\n/\n")
        command(b"pwd | cat", b"\n/\n")
        command(b"echo completed|ca\t", b"\ncompleted\n")
        command(b"cat<ms\t", b"\n/\n")
        command(b"echo piped | cat | cat | cat | cat | cat", b"\npiped\n")
        command(b"echo x | cat | cat | cat | cat | cat | cat", b"too many pipeline stages")
        command(b"echo fromfile >msg | cat; cat <msg", b"\nfromfile\n")
        output = command(b"echo ignored | cat <msg", b"\nfromfile\n")
        if b"\nignored\n" in output:
            raise RuntimeError("Pipe overrode explicit input redirection")
        command(b"echo bad >msg >other", b"duplicate redirection")
        command(b"cat msg", b"\nfromfile\n")
        command(b"echo before >msg; echo after >msg |", b"missing pipeline command")
        command(b"cat msg", b"\nbefore\n")
        command(b"cat <missing", b"not found")
        command(b"echo hello | nosuchcmd", b"not found")
        command(b"echo ok >", b"missing redirection target")
        command(b"echo recovered", b"\nrecovered\n")
        # A writer must sleep and wake repeatedly for this binary transfer.
        command(b"cat /bin/echo | cat | cat >run; ./run streamed", b"\nstreamed\n")
        command(b"echo async | cat >msg & wait", b"cat done (0)")
        command(b"cat <msg", b"\nasync\n")
        command(b'rm msg run "two words"')
        command(b"echo ac\033[Db", b"\nabc\n")
        command(b"\033[A", b"\nabc\n")
        command(b"ech\tcompleted", b"\ncompleted\n")
        command(b"ls /bi\t", b"hello  (")
        vm.stdin.write(b"echo ignored\003")
        vm.stdin.flush()
        expect(b"jOS:/$ ", b"^C\n")
        command(b"echo $?", b"\n130\n")
        command(b"cat /dev/console & wait", b"cat done (0)")
        output = command(b"mkdir busy; cd busy; sleep 60 & cd ..; jobs", b"sleep running")
        command(b"rmdir busy", b"resource busy")
        pid = re.search(rb"\[(\d+)\] sleep running", output)
        if not pid:
            raise RuntimeError("Missing background job ID")
        command(b"kill " + pid[1], b"sleep done (130)")
        command(b"rmdir busy; sleep 0 & wait", b"sleep done (0)")
        command(b"cd busy", b"not found")
        command(b"exit", b"/bin/sh exited (status 0)", b"jShell ready", prompt=b"jShell> ")
        command(b"uname", b"preemptive kernel shell", prompt=b"jShell> ")
        command(b"cpuinfo", b"FP context:", prompt=b"jShell> ")
        command(b"devices", b"ram0 driver=ramdisk", b"virtio-blk driver=virtio-blk", prompt=b"jShell> ")
        command(b"dmesg", b"[DEBUG] [driver] Bound ramdisk", prompt=b"jShell> ")
        filtered = command(b"dmesg info", b"[block] RAM block smoke test passed", prompt=b"jShell> ")
        if b"[DEBUG]" in filtered:
            raise RuntimeError("dmesg threshold ignored")
        command(b"dmesg unknown", b"Usage: dmesg", prompt=b"jShell> ")
        if os.environ.get("JOS_TEST_PANIC") == "1":
            command(b"panic vi-test", b"KERNEL PANIC", b"CPU=" + arch.encode(),
                    b"task=0 (boot)", b"jShell.c:", b"vi-test", b"#0 0x",
                    b"Recent kernel log:", b"Switching to kernel recovery shell",
                    prompt=b"System halted.")


def main(image, arch="x86_64"):
    # A disposable GPT disk, independent of the boot image. Check every
    # byte after shutdown, then boot a second guest with the same disk read-only.
    with tempfile.NamedTemporaryFile() as disk:
        disk.write(storage_image.image())
        disk.flush()
        for verify_saved in (False, True):
            run_guest(image, arch, disk.name, verify_saved)
            disk.seek(0)
            storage_image.verify(disk.read(), saved=True)


def run_guest(image, arch, disk, verify_saved, console=check_console, data_disk=None,
              firmware_vm=None):
    args = [
        "qemu-system-x86_64", "-display", "none", "-monitor", "none",
        "-serial", "stdio", "-no-reboot", "-net", "none",
        "-drive", f"file={image},format=raw,if=ide,index=0,snapshot=on",
    ]
    if firmware_vm:
        args = [*firmware_vm, "-display", "none", "-monitor", "none",
                "-serial", "stdio", "-no-reboot"]
    elif arch in ("aarch64", "riscv64"):
        arm = arch == "aarch64"
        stage = "stage2_aa64.elf" if arm else "stage2_riscv64.elf"
        addr = "0x44000000" if arm else "0x84000000"
        rv_cpu = {"hard": "rv64", "single": "rv64,d=false",
                  "soft": "rv64,d=false,f=false,zfa=false"}
        args = [
            "qemu-system-" + arch, "-M", "virt", "-m", "2G",
            "-cpu", "cortex-a53" if arm else rv_cpu[os.environ.get("JOS_RV_FP", "hard")],
            "-display", "none", "-monitor", "none", "-serial", "stdio",
            "-net", "none", "-no-reboot", "-device", "ramfb",
            "-kernel", os.path.join(os.path.dirname(image), stage),
            "-device", f"loader,file={image},addr={addr}",
        ]
        if not arm:
            args += ["-bios", "none"]
    elif arch != "x86_64":
        raise ValueError(f"Unknown architecture {arch}")
    transport = "virtio-blk-pci" if arch == "x86_64" else "virtio-blk-device"
    if arch == "x86_64":
        transport += ",disable-legacy=on"
    else:
        args += ["-global", "virtio-mmio.force-legacy=false"]
    ro = "on" if verify_saved else "off"
    args += ["-drive", f"if=none,id=probe,file={disk},format=raw,readonly={ro}",
             "-device", f"{transport},drive=probe"]
    if data_disk:
        args += ["-drive", f"if=none,id=data,file={data_disk},format=raw,readonly=on",
                 "-device", f"{transport},drive=data"]
    # Some QEMU versions enable Zfa by default. It requires F. Older
    # versions lack the property entirely, so retry only that specific error.
    while True:
        with tempfile.TemporaryFile() as errors, subprocess.Popen(
                args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors) as vm:
            try:
                console(vm, arch, verify_saved)
            except Exception as exc:
                status = vm.poll()
                errors.seek(0)
                detail = errors.read().decode(errors="replace").strip()
                if (arch == "riscv64" and "rv64,d=false,f=false,zfa=false" in args
                        and ".zfa" in detail and "not found" in detail):
                    args[args.index("-cpu") + 1] = "rv64,d=false,f=false"
                    continue
                message = (f"QEMU failure ({arch}, status={status}): {exc}\n"
                           f"{shlex.join(args)}\n{detail or 'No QEMU diagnostics'}")
                print(message, flush=True)
                raise RuntimeError(message) from exc
            finally:
                if vm.poll() is None:
                    vm.terminate()
                    try:
                        vm.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        vm.kill()
                        vm.wait()
            break
    print("\nShell smoke test passed")


if __name__ == "__main__":
    main(*sys.argv[1:])
