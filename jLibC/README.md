# jLibC

The freestanding C library for jOS user programs. The headers are starting points for the public API. The kernel and current programs build independently while the library is under development.

| Directory | Contents |
| --- | --- |
| `include/` | Public headers such as `string.h` and `stdio.h` |
| `src/string/` | Memory and string operations, one function per C file |
| `src/stdio/` | Formatted output and stream operations |
| `src/stdlib/` | Conversions and, later, allocation |
| `src/unistd/` and `src/fcntl/` | File descriptors, paths and system calls |
| `src/ctype/` and `src/errno/` | Character classification and error reporting |
| `src/internal/` | Private helpers shared by library sources |
| `tests/` | Standalone test programs, excluded from the archive |

Start with a declaration in `include/string.h` and the implementation in `src/string/strlen.c`. Use the compiler-provided `<stddef.h>` for `size_t` and `<stdint.h>` for fixed-width types. For a syscall wrapper, include `"internal/syscalls.h"` in the C file. The shared [ABI](../src/include/syscall_abi.h) defines negative errors and flag values.

## Building

From the repository root, use Clang and an archive tool such as GNU ar or llvm-ar.

```sh
make -C jLibC
make -C jLibC ARCH=aarch64
make -C jLibC ARCH=riscv64 AR=llvm-ar
```

Each command creates `build/jLibC/<arch>/libc.a`. The archive is empty until you add the first C file. The Makefile discovers `src/*.c` and `src/*/*.c` and tracks included headers. `make -C jLibC clean` removes the library builds for all targets.

The [user program startup code](../user/crt0.S) stays outside the library. When a program is ready to use jLibC, add `-IjLibC/include` to its compile command and place the matching archive after its object files at link time.
