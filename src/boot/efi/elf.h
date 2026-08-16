// File: ./src/include/elf.h
// ==============================================================================
// jOS ELF Parser Definitions
// Target:      Universal (x86_64 / ARM64)
// Description: Standard header and program header definitions required to parse
//              and relocate 64-bit ELF binaries.
// ==============================================================================

#ifndef ELF_H
#define ELF_H

// ==============================================================================
// 1. FUNDAMENTAL ELF DATA TYPES
// ==============================================================================
// Fixed-width integer aliases specified by the 64-bit System V ELF specification.

typedef unsigned long long Elf64_Addr;   // Unsigned program address (8 bytes).
typedef unsigned long long Elf64_Off;    // Unsigned file offset (8 bytes).
typedef unsigned short     Elf64_Half;   // Unsigned medium integer (2 bytes).
typedef unsigned int       Elf64_Word;   // Unsigned integer (4 bytes).
typedef unsigned long long Elf64_Xword;  // Unsigned large integer (8 bytes).


// ==============================================================================
// 2. TARGET ARCHITECTURE IDENTIFIERS
// ==============================================================================
// Dictates the target instruction set architecture (e_machine) of the binary.
// Used to verify that the loaded ELF file is compatible with the host CPU.

#define EM_X86_64   62  // Advanced Micro Devices x86-64 architecture.
#define EM_AARCH64  183 // ARM 64-bit architecture (ARMv8-A).
#define EM_RISCV    243 // RISC-V architecture.


// ==============================================================================
// 3. MAIN ELF64 HEADER STRUCTURE
// ==============================================================================
// Located at offset 0 of every ELF binary. Contains metadata describing the
// architecture, file type, and location of program/section header tables.

typedef struct {
    unsigned char e_ident[16];   // Magic bytes (0x7F 'E' 'L' 'F') and architecture info.
    Elf64_Half    e_type;        // Identifies object file type (e.g., Executable, Relocatable).
    Elf64_Half    e_machine;     // Required target instruction set architecture.
    Elf64_Word    e_version;     // Object file version.
    Elf64_Addr    e_entry;       // Virtual address of the kernel entry point (_start).
    Elf64_Off     e_phoff;       // File offset to the Program Header Table.
    Elf64_Off     e_shoff;       // File offset to the Section Header Table.
    Elf64_Word    e_flags;       // Processor-specific execution flags.
    Elf64_Half    e_ehsize;      // Size of this ELF header in bytes.
    Elf64_Half    e_phentsize;   // Size of a single Program Header Table entry.
    Elf64_Half    e_phnum;       // Total number of entries in the Program Header Table.
    Elf64_Half    e_shentsize;   // Size of a single Section Header Table entry.
    Elf64_Half    e_shnum;       // Total number of entries in the Section Header Table.
    Elf64_Half    e_shstrndx;    // Section Header Table index of section name string table.
} Elf64_Ehdr;


// ==============================================================================
// 4. PROGRAM HEADER STRUCTURE AND SEGMENT TYPES
// ==============================================================================

// Segment type flag identifying loadable program segments in RAM.
#define PT_LOAD 1

// Describes a memory segment to be mapped into memory by the bootloader.
typedef struct {
    Elf64_Word  p_type;       // Segment type (e.g., PT_LOAD for loadable segments).
    Elf64_Word  p_flags;      // Segment execution permissions (Read, Write, Execute).
    Elf64_Off   p_offset;     // Offset of the segment data relative to the start of the file.
    Elf64_Addr  p_vaddr;      // Virtual address where the segment should be mapped in RAM.
    Elf64_Addr  p_paddr;      // Physical address where the segment should be mapped (if explicit).
    Elf64_Xword p_filesz;     // Size of the segment image in the executable file, in bytes.
    Elf64_Xword p_memsz;      // Total size of the segment in RAM, in bytes (padding zero-initialized).
    Elf64_Xword p_align;      // Alignment constraints for the segment in memory.
} Elf64_Phdr;

#endif