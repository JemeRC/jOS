# jOS — Just an Operating System

jOS is an independent, Unix-like operating system written in C and assembly. It shares one kernel across x86-64, AArch64 and RV64, with a native C library and experimental support for Linux and Windows binaries. The “j” stands for *just*, both in the sense of keeping the system simple and of making it accessible to people learning how an OS works.

## Alpha VI.3 storage preview

Run `make run-home` on the host. This creates a separate `jos-home.img` for
the x86-64 BIOS guest. In the jOS shell, try the following commands.

```sh
df
cd
pwd
echo Hello from jOS > 'My first note.txt'
sync
```

Close QEMU after `sync` returns. Run `make run-home` again and check the file
with `cat '/home/My first note.txt'`. Only `/home` persists. The system still
installs its programs into a RAM filesystem at each boot.

The [math library](jLibC/README.md#user-space-math) is linked into user
programs on supported floating-point profiles. `make check-math` compares
the implementation with the host math library.

### Manual FAT32 mount

Use `make run-fat32` for a persistent 37 MiB VirtIO test image, `jos-fat32.img`.
The x86-64 BIOS guest starts with an empty `/mnt` directory. Run these commands
at the jOS prompt on the first boot.

```sh
mount /dev/vda1 /mnt
df
mkdir /mnt/docs
echo Hello from jOS > /mnt/docs/test.txt
cp /bin/echo /mnt/run
sync
umount /mnt
```

Close QEMU, start `make run-fat32` again and read the same files.

```sh
mount /dev/vda1 /mnt
cat /mnt/docs/test.txt
/mnt/run Hello from disk
umount /mnt
```

The preview supports ASCII file names up to 63 characters and 8.3 directory
names. Only the dedicated test partition
allows FAT writes. The root filesystem is still volatile. See the [FAT32
guide](docs/fat32.md) for limits, recovery and tests. Run `make check-fat32`
on the host or `make check-fat32-qemu` for two pairs of boots on each target.

### Raw sector demo

jOS now transfers raw sectors through VirtIO Block on QEMU. The [storage guide](docs/storage.md) covers PCI on x86-64, MMIO on AArch64 and RV64, MBR and GPT partitions, and write restrictions. The root filesystem still lives in RAM.

On the Linux host, install the [BIOS build tools](#tools-by-target) and Python 3, then run `make run-storage`. This x86-64 demo creates `jos-scratch.img` in the repository root and reuses it across boots. In the jOS user shell, run the following commands.

```sh
ls /dev
cat /dev/devices
cat /dev/kmsg
echo jOS saved data > /dev/vda1
cat /dev/vda1
```

Close QEMU after the prompt returns. Run `make run-storage` again, then `cat /dev/vda1`. The first line should still read `jOS saved data`. The second sector should still contain `jOS sector two`. This test partition is a fixed 1024-byte region. A shorter write leaves trailing bytes intact. Files stored in tmpfs disappear on reboot.

`make check-storage` tests the queue, PCI transport, partitions and byte access with a modeled controller. `make check-foundation` exercises the [kernel foundation](docs/kernel-foundation.md). `make check-architectures` runs the FAT32 suite and two raw storage boots per QEMU target with disposable images.

## Application compatibility

We develop common features for all three architectures and isolate CPU-specific behavior under `src/kernel/arch`. The [architecture and ABI guide](docs/architecture.md) describes the design, Linux syscall coverage and release checks.

### Try a Windows console program

The [executable loader](src/kernel/exec/exec.c) reads the file header, checks the CPU and selects the process ABI. The shell's `file` command inspects headers without running the program. Try this in the jOS user shell on x86-64 or AArch64.

```sh
file /bin/sh
file /bin/probe.exe
probe.exe
echo hello | probe.exe --copy | cat
probe.exe --copy </bin/echo >copy
./copy binary
```

The [Windows probe](user/windows/probe.c) prints `Windows PE32+ probe passed`. With `--copy` it transfers bytes between standard handles. The pipeline prints `hello`. The last two commands copy a native jOS executable through the Windows program and run the copy, which prints `binary`.

RV64 includes the x86-64 probe to test the `architecture mismatch` diagnostic. This preview runs a small subset of PE32+ console programs with ten [KERNEL32 functions](user/windows/runtime.c). It has no CPU emulator, desktop runtime or general DLL loader. Mach-O and Windows Installer databases such as MSI files are recognized only. See [format support](docs/architecture.md#executable-formats) for limits.

### Try a Linux program

The first Linux target is a small, static ELF64 program built for the guest CPU. In the jOS user shell, run the embedded [Linux ABI probe](user/abi_probe.S) directly or through a pipe.

```sh
linux /bin/abi-probe
linux abi-probe | cat
```

Both commands should print `Linux ABI probe passed`. The probe checks unknown calls and bad descriptors before writing its message. General Linux applications, dynamically linked executables and cross-CPU execution remain future work.

Use `make check-abi` for host syscall tests, `make check-exec` for format and Windows runtime tests and `make check-architectures` for those tests plus the serial suite on x86-64 BIOS, AArch64 virt and RV64 virt. The latter requires the build tools and QEMU programs for all three targets listed below.

## Native environment

**Alpha V** brings per-process working directories, environment variables, job control, pipelines, file redirection and a dynamic heap to the [user programs](user/). The [jLibC library](jLibC/README.md) provides buffered I/O, allocation, file and process APIs.

The kernel manages physical and virtual memory, handles interrupts, schedules tasks on a single CPU and runs static ELF64 and supported PE32+ programs in user mode. The default prompt runs [the user shell](user/sh.c) as `/bin/sh`. [jShell](src/kernel/shell/jShell.c) provides a recovery console inside the kernel.

## First boot in QEMU

For the x86-64 BIOS target on Linux, install Git, GNU Make, Clang, LLD, `llvm-ar` or GNU `ar`, NASM, `dosfstools`, `mtools` and QEMU with `qemu-system-x86_64`. The [user build](user/Makefile) targets the same architecture as the selected kernel.

```sh
git clone -b alpha-vi.3/storage https://github.com/JemeRC/jOS.git
cd jOS
make run-bios-64
```

The run target opens a QEMU window. Watch the terminal for serial output. The kernel runs its smoke tests automatically before starting the shell.

An intentional test named `u_fault` prints a `[USER FAULT]` line. Look for the subsequent `[OK] User-mode smoke test passed` and `[OK] ELF64 smoke test passed` messages. The [Alpha V user test](user/alpha_v.c) checks heap growth, page reuse and pipe behavior. Look for `[OK] Alpha V user heap and pipe tests passed`. The ELF64 test expects `/bin/hello` to exit with **100**. A successful boot ends at this prompt.

```text
jOS user shell (/bin/sh) - type 'help' for commands.
jOS:/$
```

### Using the shell

The prompt shows the current directory. Each native user task inherits a copy of its parent's working directory and environment. `ls` uses the current directory by default. Try these commands in order.

```text
mkdir demo; cd demo; pwd
touch "two words"; ls
cp /bin/echo copy; mv copy run
./run 'hello from jOS'
export WHO="two words"; echo "$WHO in $PWD"
export PATH=/demo:/bin; run found
rm run "two words"
cd ..; rmdir demo
export PATH=/bin
```

| Task | Commands and keys |
| --- | --- |
| Navigate | `cd` goes to `$HOME`, `cd -` returns to the previous directory, and `pwd` prints the absolute path. Paths accept `.`, `..` and repeated slashes. |
| Manage files | `mkdir`, `touch`, `rm`, `rmdir`, `cp` and `mv`. Supply a new destination filename for `cp` and `mv`. Both operate on regular files and refuse to overwrite a file. |
| Inspect a file | `file PATH` reports the recognized format and CPU when available. |
| Run programs | Names are looked up in `PATH` (initially `/bin`). A name containing `/` runs directly. Use `;` to separate commands. |
| Redirect files | `<` reads from a file, `>` creates or truncates a file, and `>>` appends. Quote filenames that contain spaces or operators. |
| Inspect the system | `help`, `pid`, `ps`, `uname`, `uptime`, `free` and `clear`. |
| Use variables | `env`, `export NAME=value` and `unset NAME`. Single quotes preserve literal text. Double quotes allow `$NAME`, `$?` (last status) and `$$` (shell PID). The shell maintains `PWD` and `OLDPWD`. |
| Edit a command | Left, Right, Home, End, Backspace and Delete edit the line. Up and Down recall up to 16 lines. `history` lists them. Tab completes commands and paths at the end of an unquoted word. |
| Manage jobs | `sleep 30 &` starts a background task and prints its PID. Use `jobs`, `kill <pid>` or `wait [pid]`. Ctrl+C cancels the input line or interrupts the foreground program with status 130. |

### Pipelines and redirection

Use `|` to connect a command's standard output to the next command's standard input. Each stage runs concurrently. `cat` reads standard input when given no filename or when a filename is `-`. This example creates a log, appends the current directory and reads both lines back.

```text
echo "Alpha V" | cat >log
pwd >>log
cat <log | cat
rm log
```

An explicit file redirection overrides the pipe for that stream. The last stage sets `$?`. Ctrl+C interrupts the foreground pipeline and sets status 130. A builtin in a pipeline runs in a separate shell, so `cd /bin | cat` leaves the current directory unchanged.

- The shell accepts 255 bytes per line, up to 6 stages per pipeline and 16 words per command. Each expanded word can contain up to 127 bytes. A piped builtin reserves two of the 16 words for `sh -b`.
- Run `jobs`, `wait`, `kill`, `history` and `exit` outside pipelines. `ps` and `clear` write directly to the console and cannot send output to a file or pipe.
- Only external commands can run in the background. Each stage occupies one of 16 job slots and has its own PID. A background command reads from `/dev/null` unless it has an input file or pipe.
- Files in `tmpfs` live in RAM and disappear on reboot.

### Recovery console

Type `exit` or press Ctrl+D on an empty line to leave the initial user shell and switch to `jShell>`. The kernel also takes this path if it cannot prepare the embedded programs, cannot start `/bin/sh`, or receives a fault exit from the shell. A failed child command returns control to the user shell.

```text
jOS:/$ exit
[... ms] [INFO] [shell] /bin/sh exited (status 0)
[... ms] [INFO] [shell] Switching to kernel recovery shell
[OK] jShell ready (type 'help')
jShell> uname
```

Use `devices` to inspect driver bindings and `dmesg warn` to see warnings and more severe events. `dmesg` prints every retained level. Use `mem`, `heap`, `ps` or `uptime` for diagnostics. Run `spawn 2` and then `ps` to inspect the two demo workers before they finish. Reboot to start a fresh user session.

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

The BIOS path expects the first hard disk (BIOS drive `0x80`) to be the primary IDE master. Stage 1 reads stage 2 from reserved FAT32 sectors 8 through 71. The build enforces the 32 KiB limit. Stage 2 follows the FAT chain to read `KRNL64.ELF`.

The older i386 BIOS target lives on [legacy/x86-32bit](https://github.com/JemeRC/jOS/tree/legacy/x86-32bit).

### Tools by target

All image builds use `make`, `clang`, `ld.lld`, `lld-link`, `dd`, `mkfs.fat` and `mcopy`. The Windows probe uses Clang and LLD to build a local import library without the Windows SDK. Additional tools depend on the boot path.

| Target | Additional build tools | QEMU and firmware |
| --- | --- | --- |
| `bios-64` | `nasm` | `qemu-system-x86_64` |
| `efi` | `mmd` | `qemu-system-x86_64` with OVMF |
| `efi-aa64` | `mmd` | `qemu-system-aarch64` with AAVMF, RAMFB and GTK display support |
| `arm64` | `llvm-objcopy` | `qemu-system-aarch64` with RAMFB |
| `riscv64` | `llvm-objcopy` | `qemu-system-riscv64` with RAMFB and the Sstc timer extension |

The two direct-boot `virt` targets load a stage-two ELF and place a FAT image in guest RAM. Use the corresponding run target to supply both files at the addresses the bootloader expects.

### Rebuilding and debugging

- **Incremental builds** track headers, linker scripts and embedded ELF and PE files. Run `make clean` once if you have objects from the old build system. Then use commands such as `make -j4 bios-64`. Cleaning removes `build/` and keeps `debug/`.
- **To check both prompts**, run `make check-shell` with Python 3 and QEMU installed. The [serial test](tests/shell_smoke.py) checks heap and pipe test results, working directories, file operations, command lookup, redirection, binary transfers through pipelines, line editing, job control and the transition to jShell after `exit`.
- **For interrupt and reset traces**, use a debug target. For example, `make debug-bios-64` writes `debug/qemu_debug_64.log`. Debug targets pass `-no-reboot -no-shutdown` to QEMU and keep serial output in the terminal.
- **If UEFI firmware detection fails**, replace the paths below with the firmware files installed on your host. Choose the command for your target.

```sh
make run-efi OPEN_VIRTUAL_MACHINE_FIRMWARE=/path/to/OVMF.fd
make run-efi-aa64 ARM_VIRTUAL_MACHINE_FIRMWARE=/path/to/QEMU_EFI.fd
```

## From bootloader to shell

1. The [bootloaders](src/boot) load `KRNL64.ELF`, set up page tables and pass a [BootInfo](src/include/bootinfo.h) structure to the kernel. BIOS and UEFI share the x86-64 kernel. Both AArch64 boot paths share the AArch64 kernel.
2. [Kernel entry and startup tests](src/kernel/kernel.c) initialize the console and physical allocator, switch to kernel page tables and a guarded stack, then test the heap, interrupts and timers. [Driver initialization](src/kernel/drivers/core/init.c) runs before the scheduler starts.
3. The [virtual file system](src/kernel/fs) mounts `tmpfs` at `/` and `devfs` at `/dev`. Regular files in `tmpfs` disappear on reboot. A unique opt-in jOS Home partition mounts at `/home`. The block nodes under `/dev` expose their backing media.
4. The kernel installs six native programs, a Linux probe and a Windows probe from the [embedded images](src/kernel/exec/embedded_user.S) in `/bin`. The [ELF64 loader](src/kernel/exec/elf64.c) runs `hello` from `tmpfs`. The [system call interface](src/include/syscall_abi.h) connects user programs to kernel services.
5. After initializing input, the boot task starts `/bin/sh` and waits for it. The shell waits for foreground commands and checks background jobs with `SYS_WAIT_NOHANG`. The recovery console uses the boot task's stack, so starting it requires no new task allocation.

## Developing jLibC

Run `cpuinfo` in either shell to see the detected hardware and selected user programs. On RV64, one default image selects LP64D, LP64F or software LP64 at boot. Run `make check-cpu check-soft-float check-hard-float` for host tests and `make check-riscv-fp` to exercise all three CPU configurations in QEMU. The [floating-point guide](docs/hard-float.md) explains the selection and the public math functions exercised at boot.

The user build links jLibC into each native program. Run `make -C jLibC test` for the host tests or `make -C jLibC` to build all three archives. See the [library guide](jLibC/README.md) for a worked example, ABI details and current limits. The shell also uses [syscall wrappers](user/jos_user.h) directly and accepts `sh -c 'cd /bin; pwd'` for noninteractive commands.

For the `unistd.h` wrappers, `sys_chdir(path)` returns zero on success. `sys_getcwd(buf, capacity)` writes a NUL-terminated absolute path and returns its length excluding the terminator. A `SYS_PATH_MAX` buffer (256 bytes) fits every valid working directory. A short buffer returns `SYS_ERR_NAMETOOLONG` without changing the destination. Both calls return negative error codes on failure.

## Longer-term goals

The project aims to add a persistent root filesystem, USB and networking drivers, an init system, user logins and a graphical desktop with native applications.

## License

jOS is distributed under the [GNU General Public License v3](LICENCE).

If you use this material in a public repository, book, tutorial or other distributed project, **attribution is required**. Please include a link back to [JemeRC/jOS](https://github.com/JemeRC/jOS).
