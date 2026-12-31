// File: ./jLibC/src/setjmp/setjmp_riscv64.S
// ==============================================================================
// jLibC setjmp()/longjmp() — RISC-V 64 LP64 / LP64D ABI
// Layout: [0..95] s0-s11, [96] ra, [104] sp,
//         [112..207] fs0-fs11 (low 32 bits on RV64F, 64 bits on RV64D)
// ==============================================================================

#ifndef JLIBC_SETJMP_SYM
#define JLIBC_SETJMP_SYM  setjmp
#endif
#ifndef JLIBC_LONGJMP_SYM
#define JLIBC_LONGJMP_SYM longjmp
#endif

.text

.p2align 2
.global JLIBC_SETJMP_SYM
.type JLIBC_SETJMP_SYM, %function
JLIBC_SETJMP_SYM:
    sd s0,    0(a0)
    sd s1,    8(a0)
    sd s2,   16(a0)
    sd s3,   24(a0)
    sd s4,   32(a0)
    sd s5,   40(a0)
    sd s6,   48(a0)
    sd s7,   56(a0)
    sd s8,   64(a0)
    sd s9,   72(a0)
    sd s10,  80(a0)
    sd s11,  88(a0)
    sd ra,   96(a0)
    sd sp,  104(a0)
#if defined(__riscv_flen) && (__riscv_flen >= 64)
    fsd fs0,  112(a0)
    fsd fs1,  120(a0)
    fsd fs2,  128(a0)
    fsd fs3,  136(a0)
    fsd fs4,  144(a0)
    fsd fs5,  152(a0)
    fsd fs6,  160(a0)
    fsd fs7,  168(a0)
    fsd fs8,  176(a0)
    fsd fs9,  184(a0)
    fsd fs10, 192(a0)
    fsd fs11, 200(a0)
#elif defined(__riscv_flen) && (__riscv_flen == 32)
    fsw fs0,  112(a0)
    fsw fs1,  120(a0)
    fsw fs2,  128(a0)
    fsw fs3,  136(a0)
    fsw fs4,  144(a0)
    fsw fs5,  152(a0)
    fsw fs6,  160(a0)
    fsw fs7,  168(a0)
    fsw fs8,  176(a0)
    fsw fs9,  184(a0)
    fsw fs10, 192(a0)
    fsw fs11, 200(a0)
#endif
    li a0, 0
    ret
.size JLIBC_SETJMP_SYM, .-JLIBC_SETJMP_SYM

.p2align 2
.global JLIBC_LONGJMP_SYM
.type JLIBC_LONGJMP_SYM, %function
JLIBC_LONGJMP_SYM:
    ld s0,    0(a0)
    ld s1,    8(a0)
    ld s2,   16(a0)
    ld s3,   24(a0)
    ld s4,   32(a0)
    ld s5,   40(a0)
    ld s6,   48(a0)
    ld s7,   56(a0)
    ld s8,   64(a0)
    ld s9,   72(a0)
    ld s10,  80(a0)
    ld s11,  88(a0)
    ld ra,   96(a0)
    ld sp,  104(a0)
#if defined(__riscv_flen) && (__riscv_flen >= 64)
    fld fs0,  112(a0)
    fld fs1,  120(a0)
    fld fs2,  128(a0)
    fld fs3,  136(a0)
    fld fs4,  144(a0)
    fld fs5,  152(a0)
    fld fs6,  160(a0)
    fld fs7,  168(a0)
    fld fs8,  176(a0)
    fld fs9,  184(a0)
    fld fs10, 192(a0)
    fld fs11, 200(a0)
#elif defined(__riscv_flen) && (__riscv_flen == 32)
    flw fs0,  112(a0)
    flw fs1,  120(a0)
    flw fs2,  128(a0)
    flw fs3,  136(a0)
    flw fs4,  144(a0)
    flw fs5,  152(a0)
    flw fs6,  160(a0)
    flw fs7,  168(a0)
    flw fs8,  176(a0)
    flw fs9,  184(a0)
    flw fs10, 192(a0)
    flw fs11, 200(a0)
#endif
    sext.w a1, a1
    seqz   a0, a1
    addw   a0, a0, a1        // Return 1 if val == 0, else val.
    ret
.size JLIBC_LONGJMP_SYM, .-JLIBC_LONGJMP_SYM

.section .note.GNU-stack,"",%progbits
