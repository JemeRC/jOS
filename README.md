# jOS — Just an Operating System

jOS is an independent, Unix-like operating system written in C and assembly. It shares one kernel across x86-64, AArch64 and RV64, with a native C library and experimental support for Linux and Windows binaries. The “j” stands for *just*, both in the sense of keeping the system simple and of making it accessible to people learning how an OS works.

## Alpha VII development

This branch is a development preview. The [Alpha VII guide](docs/alpha-vii.md)
maps the kernel directories, explains what each application profile can run
and lists the remaining release checks. The [roadmap to Alpha VIII](docs/alpha-viii.md)
sets the order of work and acceptance tests. To try the new shell alongside an
existing installation, start with `make run ROOT_IMAGE=jos-root-vii-x86_64-hard.img`.
Choose a different image name for each CPU and floating-point profile.

Start with `make run` for x86-64 BIOS, `make run-arm64` for AArch64 or
`make run-riscv64` for RV64. See [first boot](#first-boot-in-qemu) for the
tools. The run target creates a 37 MiB VirtIO disk next to the Makefile.
On first boot jOS installs `/sbin/init` and the user programs. On later
boots it loads them from the same FAT32 volume.

At the jOS prompt, try the following commands.

```sh
df
ps
cat /proc/compat
cat /proc/mounts
cd
pwd
echo Hello from jOS > 'My first note.txt'
sync
```

Wait for the prompt, close QEMU and run the same target again.
`cat '/home/My first note.txt'` should print `Hello from jOS`.
The root filesystem includes `/bin`, `/sbin`, `/etc`, `/home` and `/var`.
Files in `/tmp` live in RAM. The kernel supplies `/dev` and read-only [`/proc` snapshots](docs/kernel-foundation.md#inspect-a-boot) at boot.

**Keep the disk when rebuilding.** The default filename is
`jos-root-<architecture>-<USER_FP>.img`, for example `jos-root-x86_64-hard.img`.
`make clean` leaves it in place. Recompiling the kernel does not update
already installed user programs. To try updated binaries on a fresh disk,
use `make run ROOT_IMAGE=jos-root-experiment.img`. Reuse that name for later
sessions. Older home, FAT32 and scratch images stay separate.

If a write is interrupted, stop the VM and [inspect the root image](docs/fat32.md#offline-recovery)
with `python3 tools/check_root.py IMAGE`. Recovery writes a separate image
and refuses conflicting live chains.

| Command on the host | What it runs |
| --- | --- |
| `make run` | Normal boot with the persistent system disk |
| `make DEBUG=1 run` | Boot diagnostics and demo programs in RAM, with no system disk attached |
| `make check-host` | Host tests including jLibC, CPU profiles and the modeled storage controller |
| `make run DATA_IMAGE=build/linux.img` | Attach an extra disk read-only. See the [ext2 walkthrough](docs/storage.md#read-an-ext2-volume). |
| `make check-ext2` | Test the read-only driver and optionally run against volumes made by `mke2fs` |
| `make check-boot` | Test the shared ELF reader and fragmented, truncated and cyclic FAT32 files on the host |
| `make check-boot-qemu` | Report kernel read sizes and boot large images through VirtIO BIOS, AArch64 virt and RV64 virt |
| `make check-system` | Test normal boot, FAT32 persistence, ext2 transfers, package identification and recovery on three QEMU targets |
| `make check-uefi` | Test large kernels with OVMF and AAVMF, plus installation and restart through BIOS and Arm virt |
| `make check` | Host checks, normal boot checks and debug serial suites on all three architectures |

See the [FAT32 guide](docs/fat32.md) for disk selection, recovery and limits,
the [storage guide](docs/storage.md) for device discovery and the
[math library](jLibC/README.md#user-space-math) for floating-point support.

## Application compatibility

We develop common features for all three architectures and isolate CPU-specific behavior under `src/kernel/arch`. The [architecture and ABI guide](docs/architecture.md) describes the design, Linux syscall coverage and release checks.

Use `cat /proc/compat` to see support on the current CPU. The `file` command
also recognizes macOS and iOS Mach-O targets, Android DEX and selected APK
and IPA packages. Those targets have no runtime yet. Identification uses
the bytes inside each file and never installs a package.

The example programs in this section ship with `DEBUG=1`. Use
`make DEBUG=1 run` or the corresponding debug build for another CPU.
The executable loaders remain available during normal boot.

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

Both commands should print `Linux ABI probe passed`. The probe checks unknown calls and bad descriptors, opens `/bin/sh` with `openat`, checks the close-on-exec flag with `fcntl` and closes the descriptor. General Linux applications, dynamically linked executables and cross-CPU execution remain future work.

Use `make check-abi` for host syscall tests, `make check-exec` for format and Windows runtime tests and `make check-architectures` for those tests plus the serial suite on x86-64 BIOS, AArch64 virt and RV64 virt. The latter requires the build tools and QEMU programs for all three targets listed below.

## Native environment

jOS supports per-process working directories, environment variables, job control, pipelines, file redirection and a dynamic heap for [user programs](user/). The [jLibC library](jLibC/README.md) provides buffered I/O, allocation, file and process APIs.

The kernel manages physical and virtual memory, handles interrupts, schedules tasks on a single CPU and runs static ELF64 and supported PE32+ programs in user mode. The default prompt runs [the user shell](user/sh.c) as `/bin/sh`. [jShell](src/kernel/shell/jShell.c) provides a recovery console inside the kernel.

## First boot in QEMU

For the x86-64 BIOS target on Linux, install Git, Python 3, GNU Make, Clang, LLD, `llvm-ar` or GNU `ar`, NASM, `dosfstools`, `mtools` and QEMU with `qemu-system-x86_64`. The [user build](user/Makefile) targets the same architecture as the selected kernel.

```sh
git clone https://github.com/JemeRC/jOS.git
cd jOS
make run
```

The run target opens a QEMU window. Watch the terminal for serial output.
Look for `Mounted FAT32 root` and the user prompt.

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
| Manage files | `mkdir`, `touch`, `rm`, `rmdir`, `cp` and `mv`. Use `cp file1 file2 folder/` or `mv file folder/` to keep basenames. A single regular file can also use a new filename. Existing files are preserved. Moves stay on one volume. |
| Inspect a file | `file PATH` reports the recognized format and CPU when available. |
| Run programs | Names are looked up in `PATH` (initially `/bin`). A name containing `/` runs directly. Use `;` to separate commands. |
| Redirect files | `<` reads from a file, `>` creates or truncates a file, and `>>` appends. Quote filenames that contain spaces or operators. |
| Manage disks | `df` lists disk volumes, `mount DEVICE PATH` detects FAT32 or ext2, `sync` flushes writes and `umount PATH` detaches the volume. |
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

At `jShell>`, type `usershell` to open a new interactive session.
It tries `/bin/sh` first and falls back to the embedded shell if loading fails.
Use `run ls /bin` or `run /bin/echo hello` to launch a program directly.
Arguments are separated by whitespace. The program runs in user mode
and returns control to jShell when it exits. Use `df` to check for a
persistent root before saving files. The embedded shell cannot restore
other missing programs.

Type `exit` or press Ctrl+D on an empty line to leave the initial user shell and switch to `jShell>`. The kernel enters recovery when setup is incomplete or init or the login shell fails. If the root disk is unavailable, jOS starts a temporary RAM session and warns that changes will be lost on reboot. A failed child command returns control to the user shell.

```text
jOS:/$ exit
/bin/sh exited (status 0)
[... ms] [INFO] [boot] init exited (status 0)
[... ms] [INFO] [shell] Switching to kernel recovery shell
[OK] jShell ready (type 'help')
jShell> uname
```

Use `devices` to inspect driver bindings and `dmesg warn` to see warnings and more severe events. `dmesg` prints every retained level. Use `mem`, `heap`, `ps` or `uptime` for diagnostics. The demo commands `spawn` and `panic` require `DEBUG=1`. Reboot to start a fresh user session.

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

### How the boot image is loaded

All five paths use the same [ELF64 reader](src/boot/common/elf_load.h).
It checks the CPU, file bounds, segment order and executable entry point
before allocating memory. It reads `PT_LOAD` data into the final pages and
zeros BSS and padding. No temporary copy of the complete file is needed.
The mapped span must fit in contiguous usable RAM and end before the
[kernel stack guard](src/include/bootinfo.h) at `0xFFFFFFFF90000000`.

- **BIOS** uses INT 13h extensions (EDD) on the drive supplied in `DL`.
  [Stage 1](src/boot/bios/stage1.asm) reads the linked size of stage 2
  starting at sector 8. The 16-bit code stays below 64 KiB. The complete
  stage may occupy `0x7E00` through `0x5FFFF` (705 sectors, 352.5 KiB).
  The next 64 KiB hold the EDD transfer buffer. This layout requires
  576 KiB of conventional memory. The [loader](src/boot/bios/loader.c)
  checks E820 before writing the kernel and transfers up to 127 sectors per call.
- **UEFI** uses the firmware file protocol to seek to each segment.
  Firmware allocates one contiguous range for the kernel.
- **AArch64 and RV64 virt** reserve the bootloader, disk, device tree
  and firmware ranges before choosing a destination. The kernel and optional
  framebuffer can move if their preferred addresses are busy. QEMU loads
  stage 2 separately via `-kernel`.

[Boot volumes](tools/boot_image.py) start at 64 MiB and grow with the payload.
The virt disk starts 64 MiB into guest RAM. BIOS and virt use the
[shared FAT32 reader](src/boot/common/fat.h) with 512-byte sectors. It
checks cluster chains and groups contiguous reads. The writable root disk
has a separate layout and is untouched by boot image builds.

`make check-boot-qemu` reports bytes requested from each kernel ELF and
models BIOS transfer counts on the generated image. These counts measure
I/O volume. Firmware, storage and emulator speed also affect elapsed time.
The tests move executable code beyond 34 MiB, extend the last load by
7 MiB of file-backed data and require a working user shell.
The BIOS case also puts live stage 2 code past the first 64 KiB and boots
with a VirtIO drive. Both direct virt cases extend BSS to force relocation
of the kernel and framebuffer.

The older i386 BIOS target lives on [legacy/x86-32bit](https://github.com/JemeRC/jOS/tree/legacy/x86-32bit).

### Tools by target

All image builds use `make`, `clang`, `ld.lld`, `lld-link`, Python 3, `mkfs.fat` and `mcopy`. The Windows probe uses Clang and LLD to build a local import library without the Windows SDK. Additional tools depend on the boot path.

| Target | Additional build tools | QEMU and firmware |
| --- | --- | --- |
| `bios-64` | `nasm` | `qemu-system-x86_64` |
| `efi` | `mmd` | `qemu-system-x86_64` with OVMF |
| `efi-aa64` | `mmd` | `qemu-system-aarch64` with AAVMF, RAMFB and GTK display support |
| `arm64` | — | `qemu-system-aarch64` with RAMFB |
| `riscv64` | — | `qemu-system-riscv64` with RAMFB and the Sstc timer extension |

The two direct-boot `virt` targets load a stage-two ELF and place a FAT image in guest RAM. Use the corresponding run target to supply both files at the addresses the bootloader expects.

### Rebuilding and debugging

`DEBUG=1` selects a separate build under `build/debug/`. The debug-only
[boot tests](src/kernel/debug/boot_tests.c) include an intentional `u_fault`
followed by the user-mode and ELF64 success messages. The user test
`/bin/hello` should exit with status 100. The `debug-*` targets enable
QEMU logging and respect the same `DEBUG` setting.

- **Incremental builds** track headers, linker scripts and embedded ELF and PE files. Run `make clean` once if you have objects from the old build system. Then use commands such as `make -j4 bios-64`. Cleaning removes `build/` and keeps `debug/`.
- **To check both prompts**, run `make check-shell` with Python 3 and QEMU installed. The [serial test](tests/shell_smoke.py) checks heap and pipe test results, working directories, file operations, command lookup, redirection, binary transfers through pipelines, line editing, job control and the transition to jShell after `exit`.
- **For interrupt and reset traces**, use a debug target. For example, `make debug-bios-64` writes `debug/qemu_debug_64.log`. Debug targets pass `-no-reboot -no-shutdown` to QEMU and keep serial output in the terminal.
- **Split UEFI firmware** uses a matching `_VARS` template next to the `_CODE` image. QEMU snapshots firmware variables and the EFI boot medium. A normal run still saves changes to the separate system disk.
- **If UEFI firmware detection fails**, replace the paths below with the firmware files installed on your host. Choose the command for your target.

```sh
make run-efi OPEN_VIRTUAL_MACHINE_FIRMWARE=/path/to/OVMF.fd
make run-efi-aa64 ARM_VIRTUAL_MACHINE_FIRMWARE=/path/to/QEMU_EFI.fd
```

## From bootloader to shell

1. The [bootloaders](src/boot) load `KRNL64.ELF`, set up page tables and pass a [BootInfo](src/include/bootinfo.h) structure to the kernel. BIOS and UEFI share the x86-64 kernel. Both AArch64 boot paths share the AArch64 kernel.
2. [Kernel startup](src/kernel/kernel.c) initializes the console, memory managers, interrupts, timer, drivers and scheduler. Required mapping checks run on every boot.
3. [System setup](src/kernel/fs/system.c) selects a unique `jOS Root` partition, installs the native programs only on a fresh marked volume and mounts `devfs` and `tmpfs` at `/dev` and `/tmp`.
4. The boot task (PID 0) launches [init](user/init.c) as PID 1. It sets `HOME` and starts `/bin/sh`. The [system call interface](src/include/syscall_abi.h) connects these programs to kernel services.
5. The user shell manages foreground commands and background jobs. When the shell exits, init collects its status and exits. The boot task syncs the filesystems and enters jShell on its own stack.

## Developing jLibC

Run `cpuinfo` in either shell to see the detected hardware and selected user programs. On RV64, a fresh disk gets LP64D, LP64F or software LP64 on first boot. Run `make check-cpu check-soft-float check-hard-float` for host tests and `make check-riscv-fp` to exercise all three CPU configurations in QEMU. The [floating-point guide](docs/hard-float.md) explains the selection and the public math functions exercised during debug boot.

The user build links jLibC into each native program. Run `make -C jLibC test` for the host tests or `make -C jLibC` to build all three archives. See the [library guide](jLibC/README.md) for a worked example, ABI details and current limits. The shell also uses [syscall wrappers](user/jos_user.h) directly and accepts `sh -c 'cd /bin; pwd'` for noninteractive commands.

For the `unistd.h` wrappers, `sys_chdir(path)` returns zero on success. `sys_getcwd(buf, capacity)` writes a NUL-terminated absolute path and returns its length excluding the terminator. A `SYS_PATH_MAX` buffer (256 bytes) fits every valid working directory. A short buffer returns `SYS_ERR_NAMETOOLONG` without changing the destination. Both calls return negative error codes on failure.

## Next milestones

The [Alpha VIII plan](docs/alpha-viii.md) starts with recoverable upgrades
and process cleanup. Its end-to-end test is a document edited, processed
and recovered across boots on each of the three target CPUs.

## License

jOS is distributed under the [GNU General Public License v3](LICENCE).

If you use this material in a public repository, book, tutorial or other distributed project, **attribution is required**. Please include a link back to [JemeRC/jOS](https://github.com/JemeRC/jOS).
