# jOS — Just an Operating System

jOS is an educational, bare-metal operating system written in C and assembly. It follows the path from firmware to an interactive shell on x86-64, AArch64 and RV64. The “j” stands for *just*, both in the sense of keeping the system simple and of making it accessible to people learning how an OS works.

The current milestone is **Alpha IV**. The kernel manages physical and virtual memory, handles interrupts, schedules tasks on a single CPU and runs static ELF64 programs in user mode. The interactive prompt runs [jShell](src/kernel/shell/jShell.c), a kernel diagnostic shell.

## First boot in QEMU

For the x86-64 BIOS target on Linux, install Git, GNU Make, Clang, LLD, NASM, `dosfstools`, `mtools` and QEMU with `qemu-system-x86_64`. Both `clang` and `ld.lld` need x86-64, AArch64 and RISC-V support. The [user build](user/Makefile) currently builds programs for all three architectures even when you select one disk image.

```sh
git clone https://github.com/JemeRC/jOS.git
cd jOS
make run-bios-64
```

The run target opens a QEMU window. Watch the terminal for serial output. The kernel runs its smoke tests automatically before starting the shell.

An intentional test named `u_fault` prints a `[USER FAULT]` line. Look for the subsequent `[OK] User-mode smoke test passed` and `[OK] ELF64 smoke test passed` messages. The ELF64 test expects `/bin/hello` to exit with **100**. A successful boot ends at this prompt.

```text
[OK] jShell ready (type 'help')
jOS>
```

Try these commands one at a time. The workers print three messages each, so run `ps` soon after `spawn 2` to see them.

```text
help
uname
mem
heap
spawn 2
ps
uptime
```

Use the serial terminal on all targets. The x86-64 kernel also accepts PS/2 keyboard input in the QEMU window.

## Build and run targets

Run `make` or `make help` to see the available commands. Use `make all` to build all five images. The [Makefile](Makefile) builds the selected image before launching QEMU.

| Architecture and boot path | Build | Run | Debug | Image under `build/` |
| --- | --- | --- | --- | --- |
| x86-64 BIOS | `make bios-64` | `make run-bios-64` | `make debug-bios-64` | `disk_bios_64.img` |
| x86-64 UEFI | `make efi` | `make run-efi` | `make debug-efi` | `disk_efi.img` |
| AArch64 UEFI | `make efi-aa64` | `make run-efi-aa64` | `make debug-efi-aa64` | `disk_efi_aa64.img` |
| AArch64 QEMU `virt` | `make arm64` | `make run-arm64` | `make debug-arm64` | `disk_arm64.img` |
| RV64 QEMU `virt` | `make riscv64` | `make run-riscv64` | `make debug-riscv64` | `disk_riscv64.img` |

The older i386 BIOS target lives on [legacy/x86-32bit](https://github.com/JemeRC/jOS/tree/legacy/x86-32bit).

### Tools by target

All image builds use `make`, `clang`, `ld.lld`, `dd`, `mkfs.fat` and `mcopy`. Additional tools depend on the boot path.

| Target | Additional build tools | QEMU and firmware |
| --- | --- | --- |
| `bios-64` | `nasm` | `qemu-system-x86_64` |
| `efi` | `lld-link`, `mmd` | `qemu-system-x86_64` with OVMF |
| `efi-aa64` | `lld-link`, `mmd` | `qemu-system-aarch64` with AAVMF, RAMFB and GTK display support |
| `arm64` | `llvm-objcopy` | `qemu-system-aarch64` with RAMFB |
| `riscv64` | `llvm-objcopy` | `qemu-system-riscv64` with RAMFB and the Sstc timer extension |

The two direct-boot `virt` targets load a stage-two ELF and place a FAT image in guest RAM. Use the corresponding run target to supply both files at the addresses the bootloader expects.

### Rebuilding and debugging

- **After editing headers, linker scripts or user programs**, run `make clean` and then rebuild without `-j`. The current Makefiles can miss changes to embedded executables and shared headers. `make clean` removes `build/` and keeps `debug/`.
- **For interrupt and reset traces**, use a debug target. For example, `make debug-bios-64` writes `debug/qemu_debug_64.log`. Debug targets pass `-no-reboot -no-shutdown` to QEMU and keep serial output in the terminal.
- **If UEFI firmware detection fails**, replace the paths below with the firmware files installed on your host. Choose the command for your target.

```sh
make run-efi OPEN_VIRTUAL_MACHINE_FIRMWARE=/path/to/OVMF.fd
make run-efi-aa64 ARM_VIRTUAL_MACHINE_FIRMWARE=/path/to/QEMU_EFI.fd
```

## From bootloader to shell

1. The [bootloaders](src/boot) load `KRNL64.ELF`, set up page tables and pass a [BootInfo](src/include/bootinfo.h) structure to the kernel. BIOS and UEFI share the x86-64 kernel. Both AArch64 boot paths share the AArch64 kernel.
2. [Kernel entry and startup tests](src/kernel/kernel.c) initialize the console and physical allocator, switch to kernel page tables and a guarded stack, then test the heap, interrupts, timers and scheduler.
3. The [virtual file system](src/kernel/fs) mounts `tmpfs` at `/` and `devfs` at `/dev`. The running system stores files in RAM. Changes disappear on reboot.
4. The [ELF64 loader](src/kernel/exec/elf64.c) runs `/bin/hello` from `tmpfs`. The [system call interface](src/include/syscall_abi.h) connects user programs to kernel services.
5. The kernel starts jShell. The [embedded programs](src/kernel/exec/embedded_user.S) are `hello`, `echo`, `ls`, `cat` and `sh`. Startup currently installs only `/bin/hello`. The [user shell](user/sh.c) is a separate program. Commands such as `echo` and `ps` at the default prompt are jShell built-ins.

## Longer-term goals

The project aims to add persistent storage, USB and networking drivers, an init system, user logins and a graphical desktop with native applications.

## License

jOS is distributed under the [GNU General Public License v3](LICENCE).

If you use this material in a public repository, book, tutorial or other distributed project, **attribution is required**. Please include a link back to [JemeRC/jOS](https://github.com/JemeRC/jOS).
