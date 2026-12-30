// File: ./src/kernel/exec/embedded_user.S
.section .rodata

#ifndef JOS_FP_MAX
#error "Missing embedded program profile"
#endif

.global g_user_fp_max
g_user_fp_max:
    .byte JOS_FP_MAX

.macro EMBED_PRIMARY name
.balign 8
.global g_\name\()_elf_start
.global g_\name\()_elf_end
g_\name\()_elf_start:
#if defined(__x86_64__)
    .incbin "build/user/x86_64/\name\().elf"
#elif defined(__aarch64__)
    .incbin "build/user/aarch64/\name\().elf"
#elif defined(__riscv) || defined(__riscv__)
    .incbin "build/user/riscv64/\name\().elf"
#endif
g_\name\()_elf_end:
.endm

// Index by CpuFp. Profiles above the build ceiling reuse the primary range.
.macro EMBED_USER_BIN name
    EMBED_PRIMARY \name
#if JOS_FP_MAX > 0
.balign 8
soft_\name\()_start:
#if defined(__x86_64__)
    .incbin "build/soft/user/x86_64/\name\().elf"
#elif defined(__aarch64__)
    .incbin "build/soft/user/aarch64/\name\().elf"
#elif defined(__riscv)
    .incbin "build/soft/user/riscv64/\name\().elf"
#endif
soft_\name\()_end:
#endif
#if defined(__riscv) && JOS_FP_MAX == 2
.balign 8
single_\name\()_start:
    .incbin "build/single/user/riscv64/\name\().elf"
single_\name\()_end:
#endif

.balign 8
.global g_\name\()_images
g_\name\()_images:
#if JOS_FP_MAX > 0
    .quad soft_\name\()_start, soft_\name\()_end
#else
    .quad g_\name\()_elf_start, g_\name\()_elf_end
#endif
#if defined(__riscv) && JOS_FP_MAX == 2
    .quad single_\name\()_start, single_\name\()_end
#else
    .quad g_\name\()_elf_start, g_\name\()_elf_end
#endif
    .quad g_\name\()_elf_start, g_\name\()_elf_end
.endm

EMBED_USER_BIN hello
EMBED_USER_BIN echo
EMBED_USER_BIN ls
EMBED_USER_BIN cat
EMBED_USER_BIN sleep
EMBED_USER_BIN sh
EMBED_USER_BIN abi_probe

#if defined(__x86_64__)
.section .note.GNU-stack,"",@progbits
#endif

.section .rodata
#if defined(__x86_64__) || defined(__aarch64__)
EMBED_PRIMARY winrt
#endif
.balign 8
.global g_pe_probe_start
.global g_pe_probe_end
g_pe_probe_start:
#if defined(__aarch64__)
    .incbin "build/user/aarch64/probe.exe"
#else
    .incbin "build/user/x86_64/probe.exe"
#endif
g_pe_probe_end:
