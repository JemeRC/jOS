// File: ./src/kernel/exec/embedded_user.S
.section .rodata

.macro EMBED_USER_BIN name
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
EMBED_USER_BIN winrt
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
