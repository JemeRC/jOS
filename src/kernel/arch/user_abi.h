#ifndef JOS_ARCH_USER_ABI_H
#define JOS_ARCH_USER_ABI_H

#include <image.h>

// Single source of truth for ELF admission and the checked user-copy path.
// The virtual address ceiling is exclusive and conservative for each CPU.
#if defined(__x86_64__)
#define ARCH_ELF_MACHINE 62U
#define ARCH_IMAGE_CPU CPU_X64
#define ARCH_USER_LIMIT 0x0000800000000000ULL
#define ARCH_LINUX_X64 1
#elif defined(__aarch64__)
#define ARCH_ELF_MACHINE 183U
#define ARCH_IMAGE_CPU CPU_ARM64
#define ARCH_USER_LIMIT 0x0000800000000000ULL
#define ARCH_LINUX_X64 0
#elif defined(__riscv) || defined(__riscv__)
#define ARCH_ELF_MACHINE 243U
#define ARCH_IMAGE_CPU CPU_RV64
#define ARCH_USER_LIMIT 0x0000004000000000ULL // Fits Sv39 and Sv48
#define ARCH_LINUX_X64 0
#else
#error "Define the user ABI for this architecture"
#endif

#endif
