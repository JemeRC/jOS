# Floating-point arithmetic in jOS

Native programs and jLibC share [user/arch.mk](../user/arch.mk). The default
`USER_FP=hard` defines `JOS_HARD_FLOAT=1`. Build both sides with the same mode.
The compiler respects dynamic rounding and leaves separate multiply and add
operations unfused. Avoid `-ffast-math` when testing NaNs, signed zero or flags.

| Target | User code | State saved per task |
| --- | --- | --- |
| x86-64 | SSE2, no AVX | FXSAVE64, including x87 and MXCSR |
| AArch64 | Armv8-A FP and SIMD | q0–q31, FPCR, FPSR |
| RV64 with F and D | RV64GC, LP64D | f0–f31 (64 bits), fcsr |
| RV64 with F only | RV64IMAFC, LP64F | f0–f31 (32 bits), fcsr |
| RV64 without F | RV64IMAC, LP64 | Software flags and rounding in user memory |

The [scheduler](../src/kernel/sched/task.c) initializes each task to the default
environment and switches FP state with interrupts masked. Kernel C must leave
the registers alone during system calls and interrupts. RV64 kernel objects use
LP64 without F/D. The context switch uses only the instructions supported by the
boot CPU. Mode stamps rebuild affected objects when changing modes.

On RV64, use `USER_FP=single` for hardware float and software double, or
`USER_FP=soft` for both precisions in software. The compiler helpers implement
basic arithmetic, comparisons, float/double conversions and 32/64-bit integer
conversions. The [integer implementation](../jLibC/src/fenv/soft_float.c)
supports four rounding directions, gradual underflow and canonical quiet NaNs.
Software environments are process-local. User threads would require TLS.

On x86-64 and AArch64 the soft build uses general registers only. Use the
integer bit-pattern API in `<jos/soft_float.h>` for that build. Normal C
`float` and `double` calls on those targets require their hardware ABI.

## Boot selection

The boot CPU determines the native program set installed into `/bin`. A
default RV64 image contains all three sets. Each is linked against its own
`crt0.o` and `libc.a`. Setting `USER_FP` limits the highest profile included
in the image. For example, `make USER_FP=single riscv64` includes LP64F
and LP64. The main output lives in `build/user`, and additional variants
live in `build/single/user` and `build/soft/user`. The PE probe stays separate.

The RV64 bootloader passes `misa` from machine mode in `a1` and leaves
`FS` off. The kernel enables FP only when F is reported and verifies the
status bits before touching `fcsr`. A zero `misa` selects software. The
existing RV64IMAC, Zicsr, Zifencei, Sv39, Sstc and QEMU virt platform
requirements still apply. The loader rejects an ELF whose declared FP ABI
exceeds the hardware context. ABI flags cannot identify every instruction
in a third-party binary. Applications must still target the available ISA.

On x86-64, CPUID determines whether the SSE2 and FXSAVE backend is usable.
AArch64 reads ID_AA64PFR0_EL1 before enabling FP and Advanced SIMD. Run
`cpuinfo` in either shell or `cat /dev/cpuinfo` in the user shell. The
hardware line reports features. `FP context` is the state preserved by the
scheduler, and `User FP` is the selected program set. AVX and RISC-V vector
features are informational and remain outside the saved context.

## Starting math.h

Use [jos/fp.h](../jLibC/include/jos/fp.h) from a library
implementation file. Both primitives select the backend for the user ABI and update the
exception flags. The public math function can decide how to set `errno`.
For example, the following wrapper is a starting point for the double version.

```c
#include <errno.h>
#include <jos/fp.h>

#if JOS_HARD_FLOAT || defined(__riscv)
double example_sqrt(double x) {
    if (x < 0.0) errno = EDOM;
    return jos_sqrt(x);
}
#endif
```

The float version calls `jos_sqrtf`. A negative zero must keep its sign.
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
make check-cpu check-hard-float check-soft-float
make USER_FP=hard check-architectures
make check-riscv-fp
```

1. The host library tests exercise rounding, signed zero, subnormals, infinities,
   invalid operations and the two square-root instructions.
2. [fp_state.c](../tests/fp_state.c) uses the host CPU and the kernel assembly
   to alternate between two register images for 4096 iterations.
3. The software suite compares 800,000 results against host arithmetic and
   libm, then exercises the compiler helpers with the jLibC software environment.
4. The QEMU suite checks the boot marker for the selected FP mode.
   [hello](../user/hard_float.c) launches another copy in child mode. Each process
   keeps its own exception flag and rounding direction. Hardware profiles also
   hold a distinct value in a register across sleep traps. Exit codes 50–59 identify failures
   in that test. The register check needs a real jOS trap. A C dispatcher in a
   host simulator can exercise the modes and flags only.
5. `check-riscv-fp` verifies RV64 ELF flags, then boots the same image on
   QEMU `rv64`, `rv64,d=false` and `rv64,d=false,f=false,zfa=false` CPUs. Each run
   checks the selected profile, the process isolation marker and both shells.
