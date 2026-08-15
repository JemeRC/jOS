// File: ./src/include/elf.h
// ==============================================================================
// jOS ELF64 Parser Structures
// Description: Standard header and program header definitions for 64-bit ELF.
// ==============================================================================

// ELF = Executable and Linkable Format

#ifndef ELF_H
#define ELF_H

#include <stdint.h>

// Standard ELF64 types
typedef uint64_t Elf64_Addr;
typedef uint64_t Elf64_Off;
typedef uint16_t Elf64_Half;
typedef uint32_t Elf64_Word;
typedef uint64_t Elf64_Xword;

// ELF64 Main Header structure
typedef struct {
    uint8_t    e_ident[16];   // Magic bytes (0x7F 'E' 'L' 'F') and architecture info
    Elf64_Half e_type;        // Object file type
    Elf64_Half e_machine;     // Target Architecture
    Elf64_Word e_version;     // Object file version
    Elf64_Addr e_entry;       // Virtual address of the entry point (_start)
    Elf64_Off  e_phoff;       // Program header table file offset
    Elf64_Off  e_shoff;       // Section header table file offset
    Elf64_Word e_flags;       // Processor-specific flags
    Elf64_Half e_ehsize;      // ELF header size in bytes
    Elf64_Half e_phentsize;   // Program header table entry size
    Elf64_Half e_phnum;       // Program header table entry count
    Elf64_Half e_shentsize;   // Section header table entry size
    Elf64_Half e_shnum;       // Section header table entry count
    Elf64_Half e_shstrndx;    // Section header string table index
} Elf64_Ehdr;

// ELF64 Program Header (Tells the bootloader where to map memory segments)
typedef struct {
    Elf64_Word  p_type;       // Segment type (e.g., PT_LOAD)
    Elf64_Word  p_flags;      // Segment permissions (R, W, X)
    Elf64_Off   p_offset;     // Segment offset in the file
    Elf64_Addr  p_vaddr;      // Virtual address to map segment to
    Elf64_Addr  p_paddr;      // Physical address to map segment to
    Elf64_Xword p_filesz;     // Segment size in the file
    Elf64_Xword p_memsz;      // Segment size in memory
    Elf64_Xword p_align;      // Segment memory alignment
} Elf64_Phdr;

// Constant to identify loadable segments in the Program Header
#define PT_LOAD 1

#endif