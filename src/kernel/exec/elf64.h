// File: ./src/kernel/exec/elf64.h
// ==============================================================================
// jOS Portable ELF64 Executable Loader Header
// Target:      Architecture-agnostic (x86_64, AArch64, RISC-V 64)
// Description: Declares ELF64 validation error codes, user address layout
//              defaults, and routines to load static ET_EXEC ELF64 binaries
//              from memory or VFS into isolated user address spaces.
// ==============================================================================

#ifndef EXEC_ELF64_H
#define EXEC_ELF64_H

#include <bootinfo.h>

// Return codes (0 = success, negative = failure).
#define ELF_OK              0
#define ELF_ERR_INVAL      -1
#define ELF_ERR_FORMAT     -2
#define ELF_ERR_ARCH       -3
#define ELF_ERR_RANGE      -4
#define ELF_ERR_PERM       -5
#define ELF_ERR_NOMEM      -6
#define ELF_ERR_IO         -7
#define ELF_ERR_TOOLARGE   -8
#define ELF_ERR_SPAWN      -9
#define ELF_ERR_NOENT     -10

// Default user-space virtual memory bounds and stack geometry.
#define ELF_USER_VA_MIN       0x0000000000001000ULL // Never map NULL page (0x0)
#define ELF_USER_STACK_PAGES  8ULL                  // 32 KiB default user stack
#define ELF_USER_STACK_TOP    0x0000000001000000ULL // 16 MiB (4 KiB guard below stack)
#define ELF_MAX_FILE_SIZE     (8ULL * 1024ULL * 1024ULL)
#define ELF_MAX_IMAGE_PAGES   4096ULL               // 16 MiB max PT_LOAD + BSS
#define ELF_MAX_PHDRS         64U

typedef struct {
    UINT64 as_root_phys; // Caller owns this until passed to task_create_user()
    UINT64 entry;        // Validated virtual entry point (_start)
    UINT64 user_sp;      // Initial 16-byte aligned user stack pointer
    UINT32 image_pages;  // Number of 4 KiB pages mapped for PT_LOAD segments
    UINT32 stack_pages;  // Number of 4 KiB pages mapped for the user stack
} Elf64LoadResult;

// Caches HHDM offset so segment bytes can be copied safely before mapping.
void elf64_init(UINT64 hhdm_offset);

// Validates and loads a static ET_EXEC ELF64 image from a memory buffer.
int  elf64_load_memory(const void* image, UINT64 image_size, Elf64LoadResult* out);

// Reads an ELF64 executable from VFS and loads it into a new user address space.
int  elf64_load_vfs(const char* path, Elf64LoadResult* out);

// Convenience helper: loads 'path' from VFS and spawns it as a user task.
// On success returns ELF_OK and writes the new TID to *out_tid (if non-NULL).
int  elf64_spawn(const char* path, const char* name, int* out_tid);

// Loads 'path' from VFS, writes argc/argv onto the new process's user stack
// via HHDM (16-byte aligned), and spawns it. Returns ELF_OK on success.
int elf64_spawn_argv(const char* path, const char* name,
                     int argc, const char* const* argv, UINT32 spawn_flags, int* out_tid);

// Converts an ELF_ERR_* code to a short diagnostic string.
const char* elf64_strerror(int err);

#endif
