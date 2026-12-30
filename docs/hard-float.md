# Floating-point arithmetic in jOS

Native programs and jLibC share [user/arch.mk](../user/arch.mk). The default
`USER_FP=hard` defines `JOS_HARD_FLOAT=1`. Build both sides with the same mode.
The compiler respects dynamic rounding and leaves separate multiply and add
operations unfused. Avoid `-ffast-math` when testing NaNs, signed zero or flags.

| Target | User code | State saved per task |
| --- | --- | --- |
| x86-64 | SSE2, no AVX | FXSAVE64, including x87 and MXCSR |
| AArch64 | Armv8-A FP and SIMD | q0–q31, FPCR, FPSR |
| RV64 | RV64GC, LP64D | f0–f31, fcsr |

The [scheduler](../src/kernel/sched/task.c) initializes each task to the default
environment and switches FP state with interrupts masked. Kernel C must leave
the registers alone during system calls and interrupts. RV64 kernel objects use
LP64 without F/D. The assembly switch enables F/D locally, and the kernel embeds
the independently linked LP64D user executables as data.

`USER_FP=soft` selects the integer-only build. This mode supplies no software
floating-point emulation. The kernel still needs the target FP hardware.
Mode stamps rebuild the affected objects when changing modes.

## Starting math.h

Use [jos/hard_float.h](../jLibC/include/jos/hard_float.h) from a library
implementation file. Both primitives return a hardware result and update the
exception flags. The public math function can decide how to set `errno`.
For example, the following wrapper is a starting point for the double version.

```c
#include <errno.h>
#include <jos/hard_float.h>

#if JOS_HARD_FLOAT
double example_sqrt(double x) {
    if (x < 0.0) errno = EDOM;
    return jos_sqrt_hw(x);
}
#endif
```

The float version calls `jos_sqrtf_hw`. A negative zero must keep its sign.
Check negative inputs using `__builtin_isnan` and `fetestexcept(FE_INVALID)`.
Clear prior flags with `feclearexcept(FE_ALL_EXCEPT)` before each independent
case. Save the original environment with `fegetenv` and restore with `fesetenv`
after changing rounding modes in tests. `FLT_ROUNDS` reads the current mode.

Add the public declarations to `jLibC/include/math.h`, list the implementation
in `JLIBC_SRCS`, and prefix standard math symbols in `jLibC/tests/host_prefix.h`
so the host tests exercise jLibC. Use numeric comparisons while decimal
formatting and parsing are pending. The two helpers cover binary32 and binary64.
Extended precision, transcendental functions and a general libm are separate work.

## Verification

Run from the repository root.

```sh
make -C jLibC test
make check-hard-float
make USER_FP=hard check-architectures
```

1. The host library tests exercise rounding, signed zero, subnormals, infinities,
   invalid operations and the two square-root instructions.
2. [fp_state.c](../tests/fp_state.c) uses the host CPU and the kernel assembly
   to alternate between two register images for 4096 iterations.
3. The QEMU suite checks the boot marker `[OK] Hard-float process isolation passed`.
   [hello](../user/hard_float.c) launches another copy in child mode. Each process
   carries a different value in a register across sleep traps, plus its own
   exception flag and rounding direction. Exit codes 50–59 identify failures
   in that test. The register check needs a real jOS trap. A C dispatcher in a
   host simulator can exercise the modes and flags only.
