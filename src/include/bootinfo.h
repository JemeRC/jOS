// File: ./src/include/bootinfo.h
// ==============================================================================
// jOS Boot Information Header
// Target:  System-wide (Bootloader and Kernel)
// Description: Defines the core data structures passed from the bootloader
//              to the kernel during the operating system handoff process.
// ==============================================================================

#ifndef BOOTINFO_H
#define BOOTINFO_H

// ==============================================================================
// 1. BASE DATA TYPES AND ABI CONVENTIONS
// ==============================================================================

// Instructs the compiler to utilize the Microsoft x64 calling convention,
// which is required by the UEFI specification for interoperability.
#define EFIAPI __attribute__((ms_abi))

// Standard fixed-width integer types utilized across the system.
typedef unsigned long long  UINTN;
typedef unsigned long long  UINT64;
typedef unsigned int        UINT32;
typedef unsigned short      UINT16;
typedef unsigned char       UINT8;
typedef unsigned short      CHAR16;
typedef signed short        INT16;

typedef UINTN               EFI_STATUS;
typedef void*               EFI_HANDLE;
typedef UINT64              EFI_PHYSICAL_ADDRESS;
typedef UINT64              EFI_VIRTUAL_ADDRESS;

// Standard success code returned by EFI operations.
#define EFI_SUCCESS 0


// ==============================================================================
// 2. FRAMEBUFFER CONFIGURATION
// ==============================================================================

// Defines the memory layout and dimensions of the linear frame buffer 
// provided by the firmware's graphics protocol.
typedef struct {
    UINT64  BaseAddress;        // Physical memory address where the video buffer begins.
    UINT64  BufferSize;         // Total size of the allocated video buffer in bytes.
    UINT32  Width;              // Horizontal resolution of the display in pixels.
    UINT32  Height;             // Vertical resolution of the display in pixels.
    UINT32  PixelsPerScanLine;  // Hardware alignment representing pixels per physical row.
} Framebuffer;


// ==============================================================================
// 3. PHYSICAL MEMORY MAP
// ==============================================================================

// Enumerates the different classifications of memory regions as dictated 
// by the UEFI specification.
typedef enum {
    EfiReservedMemoryType,
    EfiLoaderCode,
    EfiBootServicesCode,
    EfiBootServicesData,
    EfiRuntimeServicesCode,
    EfiRuntimeServicesData,
    EfiConventionalMemory,      // Represents free, usable physical system memory.
    EfiUnusableMemory,
    EfiACPIReclaimMemory,
    EfiACPIMemoryNVS,
    EfiMemoryMappedIO,
    EfiMemoryMappedIOPortSpace,
    EfiPalCode,
    EfiPersistentMemory,
    EfiMaxMemoryType
} EFI_MEMORY_TYPE;

// Describes a contiguous region of physical memory.
typedef struct {
    UINT32                  Type;               // Classification of the memory region (EFI_MEMORY_TYPE).
    UINT32                  Padding;            // Reserved padding to ensure 64-bit structure alignment.
    EFI_PHYSICAL_ADDRESS    PhysicalStart;      // Starting physical address of the memory region.
    EFI_VIRTUAL_ADDRESS     VirtualStart;       // Starting virtual address (if mapped by the firmware).
    UINT64                  NumberOfPages;      // Total size of the region defined in 4KB pages.
    UINT64                  Attribute;          // Hardware caching and protection attributes.
} EFI_MEMORY_DESCRIPTOR;

// Container structure for the complete system memory map provided by the firmware.
typedef struct {
    EFI_MEMORY_DESCRIPTOR*  Map;                // Pointer to the first descriptor in the array.
    UINT64                  MapSize;            // Total size of the descriptor array in bytes.
    UINT64                  MapKey;             // Firmware synchronization key required to exit boot services.
    UINT64                  DescriptorSize;     // Size of a single memory descriptor in bytes.
    UINT32                  DescriptorVersion;  // Version number of the descriptor structure format.
} MemoryMap;

// ==============================================================================
// 4. MAIN BOOT INFORMATION PAYLOAD
// ==============================================================================

// The primary data structure transferred from the bootloader to the kernel.
// It contains all requisite hardware information gathered during the boot phase.
typedef struct {
    Framebuffer Framebuffer;   // Parameters for initializing the display system.
    MemoryMap   MemoryMap;         // Layout of the physical memory for the memory manager.
    void*       Rsdp;           // Physical address pointer to the ACPI Root System Description Pointer.
} BootInfo;

#endif