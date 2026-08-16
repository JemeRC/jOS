// File: ./src/include/bootinfo.h
// ==============================================================================
// jOS Universal Boot Information Header
// Target:      System-wide (Bootloader and Kernel)
// Description: Defines the architecture-agnostic data structures passed from ANY 
//              bootloader (UEFI, Legacy BIOS, U-Boot for ARM) to the kernel.
// ==============================================================================

#ifndef BOOTINFO_H
#define BOOTINFO_H

// ==============================================================================
// 1. FUNDAMENTAL DATA TYPES
// ==============================================================================
// Since we lack a standard C library (<stdint.h>), we must manually define 
// fixed-width integer types to guarantee structure sizes across different compilers.

// Represents exactly 8 bits of unsigned data (1 byte).
typedef unsigned char      UINT8;

// Represents exactly 16 bits of unsigned data (2 bytes).
typedef unsigned short     UINT16;

// Represents exactly 32 bits of unsigned data (4 bytes).
typedef unsigned int       UINT32;

// Represents exactly 64 bits of unsigned data (8 bytes).
typedef unsigned long long UINT64;


// ==============================================================================
// 2. UNIVERSAL FRAMEBUFFER CONFIGURATION
// ==============================================================================
// This structure describes the linear block of memory used to draw pixels on the 
// screen.

typedef struct {
    // The physical memory address where the video hardware reads pixel data.
    UINT64 BaseAddress;
    
    // The total size of the video memory buffer allocated, in bytes.
    UINT64 BufferSize;
    
    // The number of visible pixels horizontally across the screen.
    UINT32 Width;
    
    // The number of visible pixels vertically down the screen.
    UINT32 Height;
    
    // The number of bytes per horizontal line (including hardware padding).
    // Essential for calculating exact memory offsets, regardless of color depth.
    UINT32 Pitch;

    // The color depth of the framebuffer.
    // Necessary for legacy BIOS compatibility where 24-bit modes exist.
    UINT32 Bpp;
} FrameBuffer;


// ==============================================================================
// 3. UNIVERSAL MEMORY MAP
// ==============================================================================
// Every architecture discovers memory differently (e820, UEFI GetMemoryMap, Device Tree).
// The bootloader's job is to read those complex, specific formats and translate 
// them into this simple, universal list that the OS kernel can easily understand.

// Defines the broad categories of RAM that the kernel's memory manager cares about.
typedef enum {
    // Standard RAM that is safe for the kernel and applications to use.
    MEM_USABLE = 0,

    // Hardware-reserved memory. The kernel must absolutely never write here.
    MEM_RESERVED = 1,
    
    // Memory holding ACPI/Hardware configuration tables. The kernel can read it 
    // to discover hardware, but can safely overwrite it once initialization is done.
    MEM_ACPI_RECLAIM = 2,
    
    // Non-Volatile Sleep memory. Must be preserved across reboots/sleep states.
    MEM_ACPI_NVS = 3,
    
    // Memory blocks that failed hardware checks. Do not use.
    MEM_BAD_MEMORY = 4,
    
    // Memory temporarily occupied by the bootloader or its data structures.
    // The kernel can reclaim this space once it finishes booting.
    MEM_BOOTLOADER = 5
} MemoryType;

// Describes a single, continuous chunk of physical memory.
typedef struct {
    // The absolute physical address where this memory chunk begins.
    UINT64 PhysicalStart;
    
    // The size of this chunk, measured in standard 4096-byte (4KB) pages.
    UINT64 NumberOfPages;
    
    // The classification of this chunk (use MemoryType).
    UINT32 Type;          
} MemoryDescriptor;

// The container for the entire system's memory layout.
typedef struct {
    // The physical address pointing to the first MemoryDescriptor array entry.
    // We use a 64-bit integer instead of a pointer (MemoryDescriptor*) so the 
    // size of this struct never changes between 32-bit and 64-bit environments.
    UINT64 DescriptorsAddress; 
    
    // The total number of memory descriptors present in the array.
    UINT64 DescriptorCount;    
} MemoryMap;


// ==============================================================================
// 4. MAIN SYSTEM HANDOFF PAYLOAD
// ==============================================================================
// The master structure passed to the kernel's entry point (_start). 
// It contains everything the kernel needs to bootstrap itself, without needing 
// to ask the firmware for any further assistance.

typedef struct {
    // A version number for this structure. This allows the kernel to defect if 
    // an older or newer bootloader is running, ensuring compatibility.
    UINT32 Version;              
 
    // Explicit 4-byte padding to align subsequent 64-bit fields to an 8-byte boundary.
    // Guarantees identical structure field offsets across both 32-bit and 64-bit compilers,
    // preventing System V ABI alignment mismatches between i386 and x86_64.
    UINT32 Reserved;

    // The abstracted screen configuration to allow the kernel to print text/graphics.
    FrameBuffer Framebuffer;     
    
    // The translated physical memory layout for the Physical Memory Manager (PMM).
    MemoryMap MemoryMap;         
    
    // Physical address of Root System Description Pointer (ACPI RSDP).
    // Used by x86 and server-grade ARM64 systems. Set to 0 if unsupported.
    UINT64 RsdpAddress;          

    // Physical address of the Flattened Device Tree (FDT / DTB).
    // Essential for embedded ARM64 and RISC-V hardware discovery. Set to 0 if using ACPI.
    UINT64 DtbAddress;     

    // Physical address of persistent UEFI runtime services (0 if Legacy/OpenSBI).
    UINT64 RuntimeServices;      

    // Physical address of the null-terminated command line string.
    UINT64 CommandLineAddress;

    // Physical address where the Initial RAM Disk (Initrd/Initramfs) is loaded.
    UINT64 InitrdAddress;

    // Size of the Initial RAM Disk in bytes (0 if no initrd was loaded).
    UINT64 InitrdSize;  
} BootInfo;

#endif