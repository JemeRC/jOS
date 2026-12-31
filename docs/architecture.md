# Portability and compatibility in jOS

A program should see the same documented behavior on x86-64, AArch64 and RV64. Each CPU executes its own machine code. A portable source tree still produces three executables.

## Where a feature belongs

- Keep process, filesystem and memory policy in the shared kernel. Place CPU instructions, trap frames, page table operations and interrupt controllers in `src/kernel/arch`. For example, the scheduler calls `arch_set_kernel_stack` on every switch. Only the x86-64 implementation needs to update the TSS.
- Use [arch/user_abi.h](../src/kernel/arch/user_abi.h) for ELF machine IDs and user address limits. The loader and syscall copy routines must agree on those bounds.
- Preserve the [native ABI](../src/include/syscall_abi.h) for existing binaries. Follow POSIX semantics when extending jLibC and document deviations. Linux programs use a separate number table and raw negative Linux errors.
- Add a host test for an operation and a serial test for behavior visible to a program. Exercise all three architectures before declaring a feature portable. Record hardware-specific gaps explicitly.

See [Kernel foundation](kernel-foundation.md) for diagnostic snapshots, driver lifetimes and boot discovery. See [Storage](storage.md) for the block driver, partition checks and test image.

## Executable formats

The [shared loader](../src/kernel/exec/exec.c) snapshots up to 8 MiB from the VFS. [Header inspection](../src/include/image.h) identifies a format and CPU independently of the filename. The [compatibility registry](../src/kernel/compat/registry.c) chooses a profile for that CPU and the requested ABI. A format-specific loader validates the complete image. The common launch path prepares the stack and passes the selected ABI to the scheduler. Renaming an ELF file to `.exe` leaves it an ELF file.

| Image | Launch behavior |
| --- | --- |
| Static ELF64 | Native jOS or explicit `linux` on the matching CPU. |
| PE32+ console | Windows runtime on matching x86-64 or AArch64. |
| PE32 | Identified only. No 32-bit process mode. |
| Mach-O 64 and universal | Detection only. A complete little-endian thin command list can identify macOS or iOS. Universal images stay generic. |
| Android DEX, APK | DEX 035 and 037–040 headers, or a ZIP with `AndroidManifest.xml` and either `classes.dex` or `resources.arsc`. No ART runtime or package manager. |
| iOS IPA | A ZIP with `Payload/<name>.app/Info.plist`. No extraction, installation or execution. |
| Windows Installer database | Identified by the root storage class in a compound file. MSI, MSM and PCP share this class. No installation actions run. |

`file PATH` reads the first 4096 bytes and can seek to the compound file directory or the ZIP directory. A header beyond that window may be missed. The [package probe](../src/include/package.h) checks record bounds and matching local marker names without decompressing anything. It targets ordinary single-disk ZIP32 files with up to 4096 entries and marker paths of at most 256 bytes. An ambiguous directory stays ZIP. These are identification hints. No signature, manifest semantics or payload integrity checks are performed.

### Windows console runtime

The [PE planner](../src/kernel/compat/windows/pe_plan.c) checks the [PE format](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format) before mapping any pages. It supports the preferred image base, 4 KiB section alignment, an image of up to 8 MiB, 32 sections and 128 named imports from `KERNEL32.dll`. It rejects writable executable sections and conflicts with the user stack, heap and runtime. There is no rebasing, TLS, delay loading, CLR or support for arbitrary DLLs.

The [mapper](../src/kernel/compat/windows/pe64.c) loads a bundled ELF runtime at `0x02800000` in the same user address space as the PE image. It fills import slots from the runtime's read-only export table before mapping each page with its final permissions. The runtime starts with the PE entry address followed by argc, argv pointers and a null pointer. It reconstructs a byte-string command line and calls the PE entry point using the guest calling convention.

The [user runtime](../user/windows/runtime.c) translates these calls to jOS operations.

| Operations | Preview scope |
| --- | --- |
| `GetStdHandle`, `ReadFile`, `WriteFile` | Synchronous standard input, output and error, including pipes and redirection. |
| `GetCommandLineA`, `GetCurrentProcessId`, `ExitProcess` | Shell arguments, jOS task ID and exit status. |
| `GetTickCount64`, `Sleep` | jOS uptime and sleep in milliseconds. |
| `GetLastError`, `SetLastError` | One error value per single-threaded process. |

The probe imports six functions and links without a C runtime. To extend this profile, update the [export list](../src/include/winrt.h), [import library definition](../user/windows/kernel32.def), implementation and [host tests](../tests/winrt.c) together. The runtime shares the program's permissions. Use trusted test programs.

## Following a Linux call

The shell recognizes `linux PROGRAM [ARG ...]` as a launch prefix. It resolves PROGRAM through PATH, removes the prefix from argv and sets `SYS_SPAWN_LINUX`. This works independently for each pipeline stage. An ordinary ELF64 header can describe either ABI, so the shell leaves unprefixed ELF64 launches native.

The [ELF loader](../src/kernel/exec/elf64.c) accepts matching static ET_EXEC files and rejects PT_INTERP. The common launch path supplies a 16-byte aligned stack with argc, argv, an empty envp and an auxiliary vector containing AT_PAGESZ, AT_ENTRY and AT_NULL. The scheduler records the ABI before the task becomes runnable.

| CPU | Linux instruction | Call number | First three arguments | Result |
| --- | --- | --- | --- | --- |
| x86-64 | `syscall` | rax | rdi, rsi, rdx | rax |
| AArch64 | `svc #0` | x8 | x0, x1, x2 | x0 |
| RV64 | `ecall` | a7 | a0, a1, a2 | a0 |

Native x86-64 programs retain `int 0x80`. Linux entry switches to the active kernel stack and builds an interrupt frame for `iretq`. The entry scratch slot is single-CPU only. Move this state to per-CPU storage before enabling SMP. AArch64 and RV64 share their existing native trap paths with Linux tasks.

The [adapter](../src/kernel/compat/linux/syscalls.c) translates an allowlist into shared operations using the checked user-copy path. Unknown calls return `-ENOSYS`. For example, Linux x86-64 call 0 means read while native call 0 means exit. No unknown number falls through to the native table.

## Linux syscall coverage

[Linux x86-64 numbers](https://github.com/torvalds/linux/blob/master/arch/x86/entry/syscalls/syscall_64.tbl) and [generic numbers](https://github.com/torvalds/linux/blob/master/include/uapi/asm-generic/unistd.h) map to these operations.

| Area | Supported subset |
| --- | --- |
| Descriptors | read, write, close, lseek, dup and dup3 (zero flags or `O_CLOEXEC`). x86-64 additionally has dup2 and pipe. AArch64 and RV64 have pipe2 with zero flags. |
| fcntl | F_DUPFD, F_DUPFD_CLOEXEC, F_GETFD, F_SETFD, F_GETFL and F_SETFL. Only the close-on-exec descriptor bit, access modes and append status are represented. |
| Process | getpid, getppid, sched_yield, exit, exit_group for single-threaded processes |
| Paths | chdir and getcwd, including the terminating NUL in the Linux return count |
| Existing files | `openat(AT_FDCWD, path, flags)` on all three CPUs, plus `open` on x86-64. Access modes, append, writable truncation and `O_CLOEXEC` are supported. Other directory descriptors return ENOSYS. Creation and other unsupported flags return EINVAL. |
| Memory | brk in the existing 4 MiB jOS heap window, returning the unchanged break on failure |

Each task currently owns a private descriptor table. The adapter can set
`FD_CLOEXEC` after allocation before returning to user code. Shared
descriptor tables would require setting this bit at allocation time.

Existing jOS limits apply, including 16 descriptors, 256-byte paths and a 32 KiB user stack. Broken pipes return EPIPE without SIGPIPE delivery. The current ABI lacks mmap, TLS, signals, threads, a dynamic linker and a complete process environment. Ordinary glibc and musl programs are outside this preview. Linux kernel modules require separate driver work.

## Reproducing the checks

1. Run `make check-abi` with a C11 host compiler. Both number tables run against a mock operation handler.
2. Run `make check-foundation` for kernel diagnostics and hardware models. Run `make check-exec` for host parser and runtime tests. Run `make -C jLibC test` for the native library.
3. Run `make check-architectures` with the [build prerequisites](../README.md#tools-by-target). The suite checks both compiled PE images and exercises Linux, pipes and the recovery console on each guest. x86-64 and AArch64 run the Windows probe and copy an ELF binary through it. RV64 checks rejection of the x86-64 probe. A dry run only verifies the build recipe.
4. On a matching Linux host, run the Linux probe directly, for example `./build/debug/user/x86_64/abi_probe.elf`. It should print `Linux ABI probe passed` and exit with status zero.

Next, extend path handling to directory descriptors and add differential tests against Linux before targeting a static C runtime.
