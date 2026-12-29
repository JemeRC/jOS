# Portability and compatibility in jOS

A program should see the same documented behavior on x86-64, AArch64 and RV64. Each CPU executes its own machine code. A portable source tree still produces three executables.

## Where a feature belongs

- Keep process, filesystem and memory policy in the shared kernel. Place CPU instructions, trap frames, page table operations and interrupt controllers in `src/kernel/arch`. For example, the scheduler calls `arch_set_kernel_stack` on every switch. Only the x86-64 implementation needs to update the TSS.
- Use [arch/user_abi.h](../src/kernel/arch/user_abi.h) for ELF machine IDs and user address limits. The loader and syscall copy routines must agree on those bounds.
- Preserve the [native ABI](../src/include/syscall_abi.h) for existing binaries. Follow POSIX semantics when extending jLibC and document deviations. Linux programs use a separate number table and raw negative Linux errors.
- Add a host test for an operation and a serial test for behavior visible to a program. Exercise all three architectures before declaring a feature portable. Record hardware-specific gaps explicitly.

## Following a Linux call

The shell recognizes `linux PROGRAM [ARG ...]` as a launch prefix. It resolves PROGRAM through PATH, removes the prefix from argv and sets `SYS_SPAWN_LINUX`. This works independently for each pipeline stage. An ordinary ELF64 header can describe either ABI, so the shell leaves unprefixed launches native.

The [ELF loader](../src/kernel/exec/elf64.c) accepts matching static ET_EXEC files and rejects PT_INTERP. It supplies a 16-byte aligned stack with argc, argv, an empty envp and an auxiliary vector containing AT_PAGESZ, AT_ENTRY and AT_NULL. The scheduler records the ABI before the task becomes runnable.

| CPU | Linux instruction | Call number | First three arguments | Result |
| --- | --- | --- | --- | --- |
| x86-64 | `syscall` | rax | rdi, rsi, rdx | rax |
| AArch64 | `svc #0` | x8 | x0, x1, x2 | x0 |
| RV64 | `ecall` | a7 | a0, a1, a2 | a0 |

Native x86-64 programs retain `int 0x80`. Linux entry switches to the active kernel stack and builds an interrupt frame for `iretq`. The entry scratch slot is single-CPU only. Move this state to per-CPU storage before enabling SMP. AArch64 and RV64 share their existing native trap paths with Linux tasks.

The [adapter](../src/kernel/syscall/linux.c) translates an allowlist into shared operations using the checked user-copy path. Unknown calls return `-ENOSYS`. For example, Linux x86-64 call 0 means read while native call 0 means exit. No unknown number falls through to the native table.

## Alpha V.1 scope

[Linux x86-64 numbers](https://github.com/torvalds/linux/blob/master/arch/x86/entry/syscalls/syscall_64.tbl) and [generic numbers](https://github.com/torvalds/linux/blob/master/include/uapi/asm-generic/unistd.h) map to these operations.

| Area | Supported subset |
| --- | --- |
| Descriptors | read, write, close, lseek, dup, pipe on x86-64 and pipe2 with zero flags on AArch64 and RV64 |
| Process | getpid, getppid, sched_yield, exit, exit_group for single-threaded processes |
| Paths | chdir and getcwd, including the terminating NUL in the Linux return count |
| Memory | brk in the existing 4 MiB jOS heap window, returning the unchanged break on failure |

Existing jOS limits apply, including 16 descriptors, 256-byte paths and a 32 KiB user stack. Broken pipes return EPIPE without SIGPIPE delivery. The current ABI lacks openat, mmap, TLS, signals, threads, a dynamic linker and a complete process environment. Ordinary glibc and musl programs are outside this preview. Linux kernel modules require separate driver work.

## Reproducing the checks

1. Run `make check-abi` with a C11 host compiler. Both number tables run against a mock operation handler.
2. Run `make -C jLibC test` for the native library.
3. Run `make check-architectures` with the [build prerequisites](../README.md#tools-by-target). Each QEMU guest runs the same shell tests, including the Linux probe, pipeline and recovery console. A dry run only verifies the build recipe.
4. On a matching Linux host, run the same probe directly, for example `./build/user/x86_64/abi_probe.elf`. It should print `Linux ABI probe passed` and exit with status zero.

Next, extend descriptor and path handling with openat and Linux flag conversion. Add differential tests for the same program on Linux and jOS before targeting a static C runtime.
