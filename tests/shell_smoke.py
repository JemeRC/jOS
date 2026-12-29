"""Run a serial console smoke test on the x86-64 BIOS image."""

import os
import selectors
import subprocess
import sys
import time


def check_console(vm):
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
                if time.monotonic() > deadline:
                    raise TimeoutError(f"Timed out waiting for {prompt!r}")
            for marker in markers:
                if marker not in data:
                    raise RuntimeError(f"Missing console output {marker!r}")

        def command(line, *markers, prompt=b"jOS> "):
            vm.stdin.write(line + b"\n")
            vm.stdin.flush()
            expect(prompt, *markers)

        expect(b"jOS> ", b"ELF64 smoke test passed", b"jOS user shell (/bin/sh)")
        command(b"help", b"builtins: help, pid, exit")
        command(b"ls /bin", *(p + b"  (" for p in (b"sh", b"hello", b"echo", b"cat", b"ls")))
        command(b"echo hello jOS", b"\nhello jOS\n")
        command(b"cat /", b"cat: error reading /", b"exit status 1")
        command(b"echo" + b" x" * 16, b"too many arguments")
        command(b"exit", b"/bin/sh exited (status 0)", b"jShell ready", prompt=b"jShell> ")
        command(b"uname", b"preemptive kernel shell", prompt=b"jShell> ")


def main(image):
    args = [
        "qemu-system-x86_64", "-display", "none", "-monitor", "none",
        "-serial", "stdio", "-no-reboot", "-net", "none", "-snapshot",
        "-drive", f"file={image},format=raw,if=ide,index=0",
    ]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            check_console(vm)
        finally:
            vm.terminate()
            try:
                vm.wait(timeout=5)
            except subprocess.TimeoutExpired:
                vm.kill()
    print("\nShell smoke test passed")


if __name__ == "__main__":
    main(sys.argv[1])
