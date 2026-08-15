// File: ./src/boot/uefi/efi_main.c
// ==============================================================================
// jOS Bare-Metal UEFI Bootloader
// Description: Loads the kernel, extracts the framebuffer, retrieves the memory
//              map and RSDP, exits UEFI services, and hands off execution.
// ==============================================================================

#include <efi_internal.h>
#include <elf.h>
#include <bootinfo.h>

// Global Unique Identifier (GUID) for the Loaded Image Protocol, used to inspect the boot medium.
EFI_GUID gEfiLoadedImageProtocolGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;

// GUID for the Simple File System Protocol, providing access to the underlying FAT filesystem.
EFI_GUID gEfiSimpleFileSystemProtocolGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;

// GUID for the Graphics Output Protocol, required to initialize and locate the VRAM framebuffer.
EFI_GUID gEfiGraphicsOutputProtocolGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;

// GUID used to request standard file metadata (such as exact file size) from the filesystem.
EFI_GUID gEfiFileInfoId = EFI_FILE_INFO_ID;

// GUID for locating the ACPI 2.0 Root System Description Pointer (RSDP) in the system tables.
EFI_GUID gAcpi20TableGuid = ACPI_20_TABLE_GUID;


// ==============================================================================
// HELPER FUNCTIONS
// ==============================================================================

// Wrapper function to print a wide-character (UTF-16) string to the UEFI console.
void EFI_Print(EFI_SYSTEM_TABLE *SystemTable, CHAR16 *String) {
    SystemTable->ConsoleOut->OutputString(SystemTable->ConsoleOut, String);
}

// Copies a specified number of bytes from a source memory location to a destination.
void EFI_Memcpy(void *Destination, const void *Source, UINTN Size) {
    UINT8 *Dest = (UINT8*)Destination;
    const UINT8 *Src = (const UINT8*)Source;
    for (UINTN i = 0; i < Size; i++) Dest[i] = Src[i];
}

// Fills a specified block of memory with a given byte value.
void EFI_Memset(void *Destination, UINT8 Value, UINTN Size) {
    UINT8 *Dest = (UINT8*)Destination;
    for (UINTN i = 0; i < Size; i++) Dest[i] = Value;
}

// Compares two 128-bit UEFI GUIDs for strict equality.
// Returns 1 if they match perfectly, or 0 if they differ.
UINT8 CompareGuid(EFI_GUID* g1, EFI_GUID* g2) {
    if (g1->Data1 != g2->Data1 || g1->Data2 != g2->Data2 || g1->Data3 != g2->Data3) return 0;
    for (UINT8 i = 0; i < 8; i++) {
        if (g1->Data4[i] != g2->Data4[i]) return 0;
    }
    return 1;
}


// ==============================================================================
// MAIN ENTRY POINT
// ==============================================================================

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    
    // Clear Console
    SystemTable->ConsoleOut->Reset(SystemTable->ConsoleOut, 0);
    EFI_Print(SystemTable, L"> jOS Bootloader Started\r\n");

    // 1. Setup File System and Load Kernel File
    EFI_Print(SystemTable, L"1.1 Initializing File System\r\n");
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    SystemTable->BootServices->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (void**)&LoadedImage);

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* FileSystem;
    SystemTable->BootServices->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&FileSystem);

    EFI_FILE_PROTOCOL* RootDir;
    FileSystem->OpenVolume(FileSystem, &RootDir);

    EFI_Print(SystemTable, L"1.2 Opening KRNL64.ELF\r\n");
    EFI_FILE_PROTOCOL* KernelFile;
    EFI_STATUS Status = RootDir->Open(RootDir, &KernelFile, L"KRNL64.ELF", EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[ERROR] KRNL64.ELF not found.\r\n");
        while(1) __asm__("hlt");
    }

    // 2. Load Kernel Raw Binary to Temporary Memory
    EFI_Print(SystemTable, L"2.  Retrieving Kernel file info\r\n");
    UINTN FileInfoSize = 0;
    EFI_FILE_INFO* FileInfo = 0;
    
    // First call: Request the required buffer size for the file information structure.
    KernelFile->GetInfo(KernelFile, &gEfiFileInfoId, &FileInfoSize, 0);
    
    // Allocate the dynamically determined size for the FileInfo metadata.
    Status = SystemTable->BootServices->AllocatePool(2, FileInfoSize, (void**)&FileInfo);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[ERROR] Failed to allocate memory for FileInfo.\r\n");
        while(1) __asm__("hlt");
    }

    // Second call: Actually populate the allocated structure with the file metadata.
    KernelFile->GetInfo(KernelFile, &gEfiFileInfoId, &FileInfoSize, FileInfo);
    UINTN BufferSize = FileInfo->FileSize; // Extract the exact file size.
    
    // Free the metadata structure as it is no longer needed.
    SystemTable->BootServices->FreePool(FileInfo);

    EFI_Print(SystemTable, L"2.  Reading Kernel into temporary buffer\r\n");
    void* FileBuffer = 0;
    
    // Allocate an exact buffer size to hold the raw ELF binary.
    Status = SystemTable->BootServices->AllocatePool(2, BufferSize, &FileBuffer);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[ERROR] Failed to allocate memory for Kernel binary.\r\n");
        while(1) __asm__("hlt");
    }

    // Read the binary from disk into RAM.
    Status = KernelFile->Read(KernelFile, &BufferSize, FileBuffer);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[ERROR] Failed to read KRNL64.ELF.\r\n");
        while(1) __asm__("hlt");
    }
    
    KernelFile->Close(KernelFile);
    RootDir->Close(RootDir);

    // 3. Parse ELF Headers and Relocate to Final Memory Addresses
    EFI_Print(SystemTable, L"3.  Parsing ELF and relocating segments\r\n");
    Elf64_Ehdr* ElfHeader = (Elf64_Ehdr*)FileBuffer;
    Elf64_Phdr* ProgramHeaders = (Elf64_Phdr*)((UINT8*)FileBuffer + ElfHeader->e_phoff);

    for (UINT16 i = 0; i < ElfHeader->e_phnum; i++) {
        if (ProgramHeaders[i].p_type == PT_LOAD) {
            UINTN PagesRequired = (ProgramHeaders[i].p_memsz + 0xFFF) / 0x1000;
            EFI_PHYSICAL_ADDRESS SegmentAddress = ProgramHeaders[i].p_paddr;

            // Allocate memory strictly at the physical address requested by the ELF segment.
            Status = SystemTable->BootServices->AllocatePages(2, 2, PagesRequired, &SegmentAddress);
            if (EFI_ERROR(Status)) {
                EFI_Print(SystemTable, L"[ERROR] Failed to allocate exact memory for ELF segment.\r\n");
                while(1) __asm__("hlt");
            }

            // Copy the segment data from the temporary buffer to its final destination.
            EFI_Memcpy((void*)SegmentAddress, (UINT8*)FileBuffer + ProgramHeaders[i].p_offset, ProgramHeaders[i].p_filesz);

            // Zero out any remaining memory if the memory size is larger than the file size (e.g., .bss section).
            if (ProgramHeaders[i].p_memsz > ProgramHeaders[i].p_filesz) {
                UINTN ZeroSize = ProgramHeaders[i].p_memsz - ProgramHeaders[i].p_filesz;
                EFI_Memset((UINT8*)SegmentAddress + ProgramHeaders[i].p_filesz, 0, ZeroSize);
            }
        }
    }
    EFI_Print(SystemTable, L"3.  Kernel ELF relocated successfully.\r\n");


    // ==========================================================================
    // SYSTEM INFORMATION GATHERING
    // ==========================================================================
    
    EFI_Print(SystemTable, L"4.  Initializing BootInfo payload\r\n");
    
    // Allocate memory for the BootInfo structure that will be passed to the kernel.
    BootInfo* boot_info = 0;
    Status = SystemTable->BootServices->AllocatePool(2, sizeof(BootInfo), (void**)&boot_info);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[ERROR] Failed to allocate memory for BootInfo.\r\n");
        while(1) __asm__("hlt");
    }
    EFI_Memset(boot_info, 0, sizeof(BootInfo));

    // 4.1 Extract Graphics Output Protocol (GOP)
    EFI_Print(SystemTable, L"4.1 Extracting GOP\r\n");
    EFI_GRAPHICS_OUTPUT_PROTOCOL* GOP;
    Status = SystemTable->BootServices->HandleProtocol(SystemTable->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (void**)&GOP);
    
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[ERROR] GOP not supported on console output.\r\n");
        while(1) __asm__("hlt");
    }

    boot_info->Framebuffer.Width                = GOP->Mode->Info->HorizontalResolution;
    boot_info->Framebuffer.Height               = GOP->Mode->Info->VerticalResolution;
    boot_info->Framebuffer.PixelsPerScanLine    = GOP->Mode->Info->PixelsPerScanLine;
    boot_info->Framebuffer.BaseAddress          = GOP->Mode->FrameBufferBase;
    boot_info->Framebuffer.BufferSize           = GOP->Mode->FrameBufferSize;

    // 4.2 Locate ACPI 2.0 RSDP in the System Configuration Tables
    EFI_Print(SystemTable, L"4.2 Locating ACPI RSDP\r\n");
    for (UINTN i = 0; i < SystemTable->NumberOfTableEntries; i++) {
        // Iterate through all configuration tables to find the ACPI RSDP.
        if ( CompareGuid(&SystemTable->ConfigurationTable[i].VendorGuid, &gAcpi20TableGuid) ) {
            boot_info->Rsdp = SystemTable->ConfigurationTable[i].VendorTable;
            break;
        }
    }

    // 4.3. Retrieve Physical Memory Map
    EFI_Print(SystemTable, L"4.3 Retrieving Memory Map (Phase 1)\r\n");
    SystemTable->BootServices->GetMemoryMap(
        &boot_info->MemoryMap.MapSize, 
        boot_info->MemoryMap.Map, 
        &boot_info->MemoryMap.MapKey, 
        &boot_info->MemoryMap.DescriptorSize, 
        &boot_info->MemoryMap.DescriptorVersion
    );
    
    EFI_Print(SystemTable, L"4.3 Allocating Pool for Memory Map\r\n");
    // Add padding (4096 bytes / 1 page) to account for fragmentation caused by AllocatePool itself.
    boot_info->MemoryMap.MapSize += 4096; 
    SystemTable->BootServices->AllocatePool(2, boot_info->MemoryMap.MapSize, (void**)&boot_info->MemoryMap.Map);
    
    EFI_Print(SystemTable, L"4.3 Retrieving Memory Map (Phase 2)\r\n");
    SystemTable->BootServices->GetMemoryMap(
        &boot_info->MemoryMap.MapSize, 
        boot_info->MemoryMap.Map, 
        &boot_info->MemoryMap.MapKey, 
        &boot_info->MemoryMap.DescriptorSize, 
        &boot_info->MemoryMap.DescriptorVersion
    );

    // ==========================================================================
    // KERNEL HANDOFF
    // ==========================================================================

    EFI_Print(SystemTable, L"> Exiting Boot Services.\r\n");
    
    // Attempt to terminate UEFI Boot Services.
    Status = SystemTable->BootServices->ExitBootServices(ImageHandle, boot_info->MemoryMap.MapKey);
    if (EFI_ERROR(Status)) {
        // The memory map altered in the background between fetching it and exiting.
        // Update the map one last time and re-attempt the exit.
        SystemTable->BootServices->GetMemoryMap(
            &boot_info->MemoryMap.MapSize, 
            boot_info->MemoryMap.Map, 
            &boot_info->MemoryMap.MapKey, 
            &boot_info->MemoryMap.DescriptorSize, 
            &boot_info->MemoryMap.DescriptorVersion
        );
        
        Status = SystemTable->BootServices->ExitBootServices(ImageHandle, boot_info->MemoryMap.MapKey);
        if (EFI_ERROR(Status)) {
            while(1) __asm__("hlt");
        }
    }

    // Cast the ELF entry point address to a callable function pointer.
    typedef void (__attribute__((sysv_abi)) *KernelEntryPoint)(BootInfo*);
    KernelEntryPoint _start = (KernelEntryPoint)ElfHeader->e_entry;

    // Execute the kernel, passing the BootInfo structure in the RDI register (System V ABI).
    _start(boot_info);

    // Failsafe halt if the kernel ever returns.
    while (1) {
        __asm__ __volatile__("cli; hlt");
    }

    return 0;
}