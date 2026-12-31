// File: ./jLibC/include/fenv.h
// ==============================================================================
// jLibC Floating-Point Environment Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ISO C11/C17 floating-point exception flags, rounding
//              direction macros, fexcept_t/fenv_t types, and environment control
//              routines mapped directly to hardware FP control/status registers.
// ==============================================================================

#ifndef JOS_JLIBC_FENV_H
#define JOS_JLIBC_FENV_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. ARCHITECTURE-SPECIFIC CONSTANTS & TYPES
// ==============================================================================

// Collective status-flag mask type.
typedef uint32_t fexcept_t;

#if defined(JOS_HARD_FLOAT) && !JOS_HARD_FLOAT
    // Keep exception and rounding constants native, even without registers.
    typedef struct { int flags, round; } fenv_t;
#endif

#if defined(__x86_64__)
    // Exception status flag bits shared by x87 SW[5:0] and MXCSR[5:0].
    #define FE_INVALID    0x0001
    #define FE_DIVBYZERO  0x0004
    #define FE_OVERFLOW   0x0008
    #define FE_UNDERFLOW  0x0010
    #define FE_INEXACT    0x0020
    #define FE_ALL_EXCEPT (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | \
                           FE_UNDERFLOW | FE_INEXACT)

    // Rounding direction encoded in x87 CW[11:10] (MXCSR[14:13] = CW << 3).
    #define FE_TONEAREST  0x0000
    #define FE_DOWNWARD   0x0400
    #define FE_UPWARD     0x0800
    #define FE_TOWARDZERO 0x0C00

#if !defined(JOS_HARD_FLOAT) || JOS_HARD_FLOAT
    // Combined 28-byte x87 environment and 32-bit MXCSR register.
    typedef struct {
        unsigned char __x87[28];
        uint32_t      __mxcsr;
    } fenv_t;
#endif

#elif defined(__aarch64__)
    // Exception status flag bits in FPSR[4:0].
    #define FE_INVALID    0x0001
    #define FE_DIVBYZERO  0x0002
    #define FE_OVERFLOW   0x0004
    #define FE_UNDERFLOW  0x0008
    #define FE_INEXACT    0x0010
    #define FE_ALL_EXCEPT (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | \
                           FE_UNDERFLOW | FE_INEXACT)

    // Rounding direction encoded in FPCR.RMode[23:22].
    #define FE_TONEAREST  0x00000000
    #define FE_UPWARD     0x00400000
    #define FE_DOWNWARD   0x00800000
    #define FE_TOWARDZERO 0x00C00000

#if !defined(JOS_HARD_FLOAT) || JOS_HARD_FLOAT
    // Saved AArch64 floating-point control and status registers.
    typedef struct {
        uint64_t __fpcr;
        uint64_t __fpsr;
    } fenv_t;
#endif

#elif defined(__riscv) && (__riscv_xlen == 64)
    // Exception status flag bits in fflags (fcsr[4:0]).
    #define FE_INEXACT    0x0001
    #define FE_UNDERFLOW  0x0002
    #define FE_OVERFLOW   0x0004
    #define FE_DIVBYZERO  0x0008
    #define FE_INVALID    0x0010
    #define FE_ALL_EXCEPT (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | \
                           FE_UNDERFLOW | FE_INEXACT)

    // Rounding direction encoded in frm (fcsr[7:5]).
    #define FE_TONEAREST  0
    #define FE_TOWARDZERO 1
    #define FE_DOWNWARD   2
    #define FE_UPWARD     3

#if !defined(JOS_HARD_FLOAT) || JOS_HARD_FLOAT
    // Saved RISC-V fcsr register.
    typedef uint32_t fenv_t;
#endif

#else
    #error "jLibC <fenv.h>: unsupported target architecture"
#endif

// Sentinel representing the default IEEE 754 floating-point environment.
#define FE_DFL_ENV ((const fenv_t*)-1)


// ==============================================================================
// 1. FLOATING-POINT EXCEPTIONS
// ==============================================================================

// Clears the supported floating-point exception flags specified by excepts.
int feclearexcept(int excepts);

// Stores the state of the exception flags in excepts into *flagp.
int fegetexceptflag(fexcept_t* flagp, int excepts);

// Raises the floating-point exceptions specified by excepts.
int feraiseexcept(int excepts);

// Sets the exception flags specified by excepts from *flagp.
int fesetexceptflag(const fexcept_t* flagp, int excepts);

// Returns the subset of excepts that are currently raised.
int fetestexcept(int excepts);


// ==============================================================================
// 2. ROUNDING DIRECTION
// ==============================================================================

// Returns the current rounding direction macro, or a negative value on error.
int fegetround(void);

// Sets the current rounding direction. Returns 0 on success, non-zero otherwise.
int fesetround(int round);


// ==============================================================================
// 3. ENVIRONMENT CONTROL
// ==============================================================================

// Saves the current floating-point environment into *envp.
int fegetenv(fenv_t* envp);

// Saves the current environment, clears all exception flags, and selects
// non-stop (masked) execution where supported.
int feholdexcept(fenv_t* envp);

// Installs the floating-point environment *envp (or defaults for FE_DFL_ENV).
int fesetenv(const fenv_t* envp);

// Restores *envp and re-raises any exceptions that were set before the call.
int feupdateenv(const fenv_t* envp);

#ifdef __cplusplus
}
#endif

#endif
