# jLibC

jLibC is the freestanding C library for jOS user programs. The [user build](../user/Makefile) links a static archive for each architecture. The standalone [Linux ABI probe](../user/abi_probe.S) bypasses jLibC and uses raw Linux calls. [crt0.S](../user/crt0.S) calls `main` and passes its result to `exit`, which runs registered handlers and flushes streams. The kernel uses its own runtime.

## Build and test

Run these commands from the repository root with GNU Make, Clang and either `llvm-ar` or GNU `ar`. The host tests also require a Linux C toolchain with AddressSanitizer and UndefinedBehaviorSanitizer.

```sh
make -C jLibC test
make check-hard-float
make -C jLibC
make -C jLibC ARCH=x86_64
make -C jLibC ARCH=aarch64
make -C jLibC ARCH=riscv64 AR=ar
```

The default build creates `build/jLibC/<arch>/libc.a` for all three architectures. `make -C jLibC clean` removes these archives and the host test binaries. After changing the syscall ABI, rebuild the kernel and user programs together.

The [host suite](tests/test_jlibc.c) prefixes library symbols with `j_` to keep the host runtime separate. [Runtime tests](tests/test_runtime.c) substitute a small in-memory model at the syscall boundary. This exercises the real stream, descriptor and environment code without invoking jOS traps on Linux. Run `make check-shell` to cover the BIOS image in QEMU, including the kernel descriptor tests and `sh -c`.

## User-space math

The [math functions](include/math.h) are in the static archive for the
hard and single profiles on all three targets. RV64 also supports the soft
profile through the software runtime. The x86-64 and AArch64 soft profiles
disable floating-point registers.

Run `make -C jLibC math-bench` for the [host comparison](tests/math_bench.c)
against Linux libm. It also runs under `make -C jLibC test`. The timing columns
are informational. The result checks cover special values, normal and
subnormal inputs and sampled exponent ranges. They assume the default rounding
mode. Passing these tolerances does not guarantee correctly rounded results.
Several long double functions still narrow to double and the portable FMA
fallback can round twice at extreme magnitudes.

The polynomial tables are checked in. To reproduce them with Python and
mpmath, run `python3 tests/math_tables.py > src/math/math_tables.h` from
`jLibC`. No table generator runs in the target build.

## Follow one call from C to the kernel

Start with [inspect.c](examples/inspect.c), a standalone example outside the default set of embedded programs.

1. [sys/stat.h](include/sys/stat.h) declares `stat()` and the metadata available to applications.
2. [stat.c](src/unistd/stat.c) calls `sys_stat()` and translates the kernel result into `struct stat` or `-1` with `errno`. The conversion code is shared with `fstat()`.
3. [jos_user.h](../user/jos_user.h) passes arguments to the architecture-specific trap using the [shared ABI](../src/include/syscall_abi.h).
4. The [kernel dispatcher](../src/kernel/syscall/syscall.c) resolves the path relative to the calling task and asks the VFS for the metadata.

To add a module, declare the API in `include/`, add its implementation to `JLIBC_SRCS` in the [Makefile](Makefile), prefix exported names in [host_prefix.h](tests/host_prefix.h) and test both success and failure. Implementation files can group related functions. [ctype.c](src/ctype/ctype.c) uses one lookup table shared by the ASCII predicates.

## What works

| Module | Scope |
| --- | --- |
| `ctype.h`, `string.h`, `limits.h` | ASCII classification and conversion, byte and string functions, integer ranges |
| `stdlib.h` | Integer conversion, sorting, searching, a dynamic heap of up to 4 MiB per process, exit handlers and environment variables |
| `stdio.h` | Buffered streams, temporary files, integer and string formatting and scanning, positioning and error reporting |
| `fcntl.h`, `unistd.h`, `sys/stat.h` | Files and directories, metadata, working directory, descriptor duplication, truncation, `pipe`, `brk`, `sbrk`, process IDs and sleep |
| `errno.h` | Per-process error state and conversion of negative syscall results |

`system(command)` runs `/bin/sh -c` and returns the raw jOS exit status. A command fits in one argument of at most 127 bytes. `system(NULL)` checks for the shell. `getcwd(NULL, 0)` returns allocated storage that the caller frees. File descriptors created by `dup` share the file offset and `O_APPEND` while `FD_CLOEXEC` belongs to each descriptor.

## Alpha V memory and pipes

The [allocator](src/stdlib/alloc.c) grows the heap in 4 KiB pages using `SYS_BRK`. The kernel zeroes new pages and returns frames when the break shrinks. `free` can release whole pages at the end of the heap. The 4 MiB limit includes allocator metadata. Use `sbrk(0)` to inspect the current break. Avoid changing it manually while using `malloc` and related calls.

`pipe(fds)` creates a blocking [pipe](../src/kernel/fs/pipe.c) with a 4 KiB buffer. Read from `fds[0]` and write to `fds[1]`. Writes up to `PIPE_BUF` (256 bytes) are atomic. Close unused descriptors promptly. A reader sees EOF once the buffer drains and all writers close. Writing without readers fails with `EPIPE`. Seeking fails with `ESPIPE`.

`sys_spawn` inherits only descriptors 0, 1 and 2, skipping any marked `FD_CLOEXEC`. The [shell](../user/shell/pipeline.c) uses `dup2` to connect each child before spawning it and restores its own streams afterwards. See the [boot test](../user/alpha_v.c) for a small example of duplicated pipe descriptors and heap growth.

## Hardware floating point

The default build supports `float` and `double` arithmetic. Use `<float.h>` for limits and `<fenv.h>` for rounding modes and exception flags. See the [hardware guide](../docs/hard-float.md) for the square-root primitives, an example for `math.h`, and the two-process boot test.

## Processes and directories

`wait()` and `waitpid(-1, ...)` collect a finished child. Use `waitpid(pid, &status, WNOHANG)` to check without blocking. Zero leaves status untouched. A collected PID returns `ECHILD` on a second wait. The [boot test](../user/alpha_v.c) checks this with a short-lived child.

`posix_spawn` and `posix_spawnp` accept NULL for the inherited environment. Custom environment arrays, nonempty file actions and nonzero spawn flags return `ENOSYS`. An unset PATH uses the default search path. An empty PATH searches the current directory.

`glob`, `ftw` and `nftw` can report resource errors when file descriptors run out. `hcreate` refuses to replace an active table. Call `hdestroy` before creating another one.

## Current limits

- `tmpfs` files disappear on reboot. `mkdir` accepts the mode for compatibility and the kernel does not enforce permission bits. `rename` moves a regular file within a filesystem and refuses to replace an existing destination.
- The task has 16 descriptors including the three standard streams. The environment has 12 slots with names up to 23 bytes and values up to 127 bytes.
- `fork`, `execv`, `execve` and `execvp` return `ENOSYS`. Use `sys_spawn` or `system` to launch a program.
- Text conversion for floating-point values is pending. The default library omits `strtod`, `strtof`, `strtold` and `atof`. The formatter and scanner handle integer and string conversions.
