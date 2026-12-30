#ifndef EXEC_ELF64_H
#define EXEC_ELF64_H

#include <exec/exec.h>

#define ELF_MAX_IMAGE_PAGES   4096ULL               // 16 MiB max PT_LOAD + BSS
#define ELF_MAX_PHDRS 64U

// Also used for the trusted ELF runtime inside a Windows address space.
int elf64_load_memory(const void* image, UINT64 size, ExecImage* out);

#endif
