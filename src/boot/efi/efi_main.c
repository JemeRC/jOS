// File: ./src/boot/efi/efi_main.c
// ==============================================================================
// Bare-Metal UEFI Bootloader Implementation
// Target:      64-bit UEFI Environment (x86_64 / ARM64)
// Description: Initializes hardware, loads kernel ELF binary from disk, extracts
//              system configuration, translates memory map, exits boot services,
//              and transfers control to kernel entry point.
// ==============================================================================

#include <efi_internal.h>
#include <elf.h>
#include <bootinfo.h>

// ==============================================================================
// 1. ARCHITECTURE-SPECIFIC MACROS AND CONFIGURATION
// ==============================================================================
// Defines uniform macros for CPU execution suspension, interrupt masking, calling
// conventions, and file names to maintain architecture-agnostic boot logic.

#if defined(__x86_64__) || defined(_M_X64)
    // Executes x86 halt instruction to suspend CPU execution until the next interrupt.
    #define CPU_HALT() __asm__ __volatile__("hlt")
    
    // Disables hardware interrupts via 'cli' and halts the CPU for unrecoverable errors.
    #define CPU_DISABLE_INTERRUPTS_AND_HALT() __asm__ __volatile__("cli; hlt")
    
    // Enforces System V AMD64 ABI required when handing off control to the x86_64 kernel.
    #define KERNEL_ABI __attribute__((sysv_abi))

    // Filename of the target kernel binary located on the FAT partition.
    #define KERNEL_FILE_NAME L"KRNL64.ELF"

#elif defined(__aarch64__) || defined(_M_ARM64)
    // Executes ARM Wait For Interrupt instruction to suspend CPU execution.
    #define CPU_HALT() __asm__ __volatile__("wfi")
    
    // Masks asynchronous interrupts via DAIF register and enters WFI state.
    #define CPU_DISABLE_INTERRUPTS_AND_HALT() __asm__ __volatile__("msr daifset, #2; wfi")
    
    // Uses default ARM64 C calling convention (AAPCS) for kernel entry.
    #define KERNEL_ABI 

    // Filename of the target kernel binary located on the FAT partition.
    #define KERNEL_FILE_NAME L"KRNL64.ELF"
#endif


// ==============================================================================
// 2. GLOBAL UEFI PROTOCOL GUID DEFINITIONS
// ==============================================================================
// Instance definitions of 128-bit GUIDs required to locate firmware protocols.

EFI_GUID gEfiLoadedImageProtocolGuid      = EFI_LOADED_IMAGE_PROTOCOL_GUID;
EFI_GUID gEfiSimpleFileSystemProtocolGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
EFI_GUID gEfiGraphicsOutputProtocolGuid   = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
EFI_GUID gEfiFileInfoId                   = EFI_FILE_INFO_ID;
EFI_GUID gAcpi20TableGuid                 = ACPI_20_TABLE_GUID;


// ==============================================================================
// 3. UTILITY AND HELPER FUNCTIONS
// ==============================================================================

// Prints a null-terminated UTF-16 string to the default UEFI console output.
void EFI_Print(EFI_SYSTEM_TABLE *SystemTable, CHAR16 *String) {
    SystemTable->ConsoleOut->OutputString(SystemTable->ConsoleOut, String);
}

// Low-level memory copy helper (equivalent to standard memcpy).
void EFI_Memcpy(void *Destination, const void *Source, UINTN Size) {
    UINT8 *Dest = (UINT8*)Destination;
    const UINT8 *Src = (const UINT8*)Source;
    for (UINTN i = 0; i < Size; i++) {
        Dest[i] = Src[i];
    }
}

// Low-level memory initialization helper (equivalent to standard memset).
void EFI_Memset(void *Destination, UINT8 Value, UINTN Size) {
    UINT8 *Dest = (UINT8*)Destination;
    for (UINTN i = 0; i < Size; i++) {
        Dest[i] = Value;
    }
}

// Compares two 128-bit GUID structures for exact equality.
UINT8 CompareGuid(EFI_GUID* g1, EFI_GUID* g2) {
    if (g1->Data1 != g2->Data1 || g1->Data2 != g2->Data2 || g1->Data3 != g2->Data3) {
        return 0;
    }
    for (UINT8 i = 0; i < 8; i++) {
        if (g1->Data4[i] != g2->Data4[i]) return 0;
    }
    return 1;
}

// Translates EFI-specific memory types into system-agnostic OS categories.
UINT32 TranslateMemoryType(UINT32 EfiType) {
    switch (EfiType) {
        case EfiConventionalMemory: return MEM_USABLE;
        case EfiACPIReclaimMemory:  return MEM_ACPI_RECLAIM;
        case EfiACPIMemoryNVS:      return MEM_ACPI_NVS;
        case EfiUnusableMemory:     return MEM_BAD_MEMORY;
        case EfiBootServicesCode:
        case EfiBootServicesData:
        case EfiLoaderCode:
        case EfiLoaderData:         return MEM_BOOTLOADER;
        default:                    return MEM_RESERVED;
    }
}

#if defined(__aarch64__) || defined(_M_ARM64)
// Synchronizes Data Cache (D-Cache) and Instruction Cache (I-Cache) for ARM64.
// Essential after dynamic code loading/relocation to satisfy Point of Unification (PoU).
static void FlushInstructionCache(void* Address, UINTN Length) {
    UINTN ctr_el0;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr_el0));

    // Extract cache line sizes for Data and Instruction caches
    UINTN d_stride = 4 << ((ctr_el0 >> 16) & 0xF);
    UINTN i_stride = 4 << (ctr_el0 & 0xF);

    UINTN start = (UINTN)Address;
    UINTN end = start + Length;

    // 1. Clean Data Cache by Virtual Address to Point of Unification (PoU)
    UINTN addr = start & ~(d_stride - 1);
    for (; addr < end; addr += d_stride) {
        __asm__ __volatile__("dc cvau, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__("dsb ish" : : : "memory");

    // 2. Invalidate Instruction Cache by Virtual Address to Point of Unification (PoU)
    addr = start & ~(i_stride - 1);
    for (; addr < end; addr += i_stride) {
        __asm__ __volatile__("ic ivau, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__("dsb ish\n\tisb" : : : "memory");
}
#endif


// ==============================================================================
// 4. MAIN BOOTLOADER ENTRY POINT
// ==============================================================================

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    
    // Clear screen for clean boot log display
    SystemTable->ConsoleOut->Reset(SystemTable->ConsoleOut, 0);
    EFI_Print(SystemTable, L"--- jOS Bootloader Started ---\r\n");

    // ==========================================================================
    // STEP 1: FILE SYSTEM INITIALIZATION & KERNEL LOADING
    // ==========================================================================
    EFI_Print(SystemTable, L"[INFO] Step 1: Initializing File System...\r\n");
    
    // Locate the Loaded Image Protocol associated with our bootloader handle
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    SystemTable->BootServices->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (void**)&LoadedImage);

    // Locate the File System Protocol on the physical device we booted from
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* FileSystem;
    SystemTable->BootServices->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&FileSystem);

    // Mount and open root volume
    EFI_FILE_PROTOCOL* RootDir;
    EFI_STATUS Status = FileSystem->OpenVolume(FileSystem, &RootDir);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[FAIL] Could not open root volume.\r\n");
        while(1) CPU_HALT();
    }
    EFI_Print(SystemTable, L"[OK] Volume opened successfully.\r\n");

    // Open target kernel ELF executable
    EFI_FILE_PROTOCOL* KernelFile;
    Status = RootDir->Open(RootDir, &KernelFile, KERNEL_FILE_NAME, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[FAIL] Kernel ELF not found on the boot partition!\r\n");
        while(1) CPU_HALT();
    }
    EFI_Print(SystemTable, L"[OK] Kernel file located.\r\n");

    // Query exact file size to allocate precise buffer space
    UINTN FileInfoSize = 0;
    EFI_FILE_INFO* FileInfo = 0;
    KernelFile->GetInfo(KernelFile, &gEfiFileInfoId, &FileInfoSize, 0);
    SystemTable->BootServices->AllocatePool(2, FileInfoSize, (void**)&FileInfo);
    KernelFile->GetInfo(KernelFile, &gEfiFileInfoId, &FileInfoSize, FileInfo);
    
    UINTN BufferSize = FileInfo->FileSize;
    SystemTable->BootServices->FreePool(FileInfo);

    // Allocate pool memory and load entire ELF file into RAM
    void* FileBuffer = 0;
    SystemTable->BootServices->AllocatePool(2, BufferSize, &FileBuffer);
    Status = KernelFile->Read(KernelFile, &BufferSize, FileBuffer);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[FAIL] Error reading Kernel ELF into memory.\r\n");
        while(1) CPU_HALT();
    }
    EFI_Print(SystemTable, L"[OK] Kernel loaded into temporary RAM buffer.\r\n");
    
    // Close file descriptors
    KernelFile->Close(KernelFile);
    RootDir->Close(RootDir);

    // ==========================================================================
    // STEP 2: PARSE ELF HEADERS & RELOCATE PROGRAM SEGMENTS
    // ==========================================================================
    EFI_Print(SystemTable, L"[INFO] Step 2: Parsing ELF headers...\r\n");
    Elf64_Ehdr* ElfHeader = (Elf64_Ehdr*)FileBuffer;
    Elf64_Phdr* ProgramHeaders = (Elf64_Phdr*)((UINT8*)FileBuffer + ElfHeader->e_phoff);

    for (UINT16 i = 0; i < ElfHeader->e_phnum; i++) {
        // Process loadable program segments exclusively
        if (ProgramHeaders[i].p_type == PT_LOAD) {
            UINTN PagesRequired = (ProgramHeaders[i].p_memsz + 0xFFF) / 0x1000;
            EFI_PHYSICAL_ADDRESS SegmentAddress = ProgramHeaders[i].p_paddr;

            // Allocate fixed physical addresses as designated by linker script.
            // EfiLoaderCode (1) is enforced for W^X compatibility on ARM64.
            Status = SystemTable->BootServices->AllocatePages(2, 1, PagesRequired, &SegmentAddress);
            if (EFI_ERROR(Status)) {
                EFI_Print(SystemTable, L"[FAIL] ELF memory allocation collision!\r\n");
                while(1) CPU_HALT();
            }

            // Copy initialized program segment data
            EFI_Memcpy((void*)SegmentAddress, (UINT8*)FileBuffer + ProgramHeaders[i].p_offset, ProgramHeaders[i].p_filesz);

            // Zero-initialize uninitialized data sections (.bss)
            if (ProgramHeaders[i].p_memsz > ProgramHeaders[i].p_filesz) {
                UINTN ZeroSize = ProgramHeaders[i].p_memsz - ProgramHeaders[i].p_filesz;
                EFI_Memset((UINT8*)SegmentAddress + ProgramHeaders[i].p_filesz, 0, ZeroSize);
            }

            // Perform cache coherence synchronization for executable code on ARM64
            #if defined(__aarch64__) || defined(_M_ARM64)
                FlushInstructionCache((void*)SegmentAddress, ProgramHeaders[i].p_memsz);
            #endif
        }
    }
    EFI_Print(SystemTable, L"[OK] Kernel segments relocated successfully.\r\n");

    // ==========================================================================
    // STEP 3: HARDWARE DISCOVERY & BOOTINFO INITIALIZATION
    // ==========================================================================
    EFI_Print(SystemTable, L"[INFO] Step 3: Gathering hardware configuration...\r\n");
    
    BootInfo* boot_info = 0;
    SystemTable->BootServices->AllocatePool(2, sizeof(BootInfo), (void**)&boot_info);
    EFI_Memset(boot_info, 0, sizeof(BootInfo));
    boot_info->Version = 1;

    // --- Framebuffer Configuration (GOP) ---
    EFI_GRAPHICS_OUTPUT_PROTOCOL* GOP;
    Status = SystemTable->BootServices->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, 0, (void**)&GOP);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[FAIL] Graphics Output Protocol (GOP) unsupported.\r\n");
        while(1) CPU_HALT();
    }
    boot_info->Framebuffer.BaseAddress = (UINT64)GOP->Mode->FrameBufferBase;
    boot_info->Framebuffer.BufferSize  = (UINT64)GOP->Mode->FrameBufferSize;
    boot_info->Framebuffer.Width       = GOP->Mode->Info->HorizontalResolution;
    boot_info->Framebuffer.Height      = GOP->Mode->Info->VerticalResolution;
    boot_info->Framebuffer.Pitch       = GOP->Mode->Info->PixelsPerScanLine;
    boot_info->Framebuffer.Bpp         = 32;
    EFI_Print(SystemTable, L"[OK] Framebuffer initialized.\r\n");

    // --- ACPI RSDP Pointer Lookup ---
    for (UINTN i = 0; i < SystemTable->NumberOfTableEntries; i++) {
        if (CompareGuid(&SystemTable->ConfigurationTable[i].VendorGuid, &gAcpi20TableGuid)) {
            boot_info->RsdpAddress = (UINT64)SystemTable->ConfigurationTable[i].VendorTable;
            break;
        }
    }
    if (boot_info->RsdpAddress) {
        EFI_Print(SystemTable, L"[OK] ACPI 2.0 RSDP located.\r\n");
    }

    // --- UEFI Runtime Services Pass-Through ---
    boot_info->RuntimeServices = (UINT64)SystemTable->RuntimeServices;

    // --- UEFI Memory Map Construction ---
    EFI_Print(SystemTable, L"[INFO] Generating UEFI Memory Map...\r\n");
    UINTN MapSize = 0, MapKey = 0, DescriptorSize = 0;
    UINT32 DescriptorVersion = 0;
    EFI_MEMORY_DESCRIPTOR* EfiMap = 0;

    // 1. Fetch initial memory map size requirements (adding buffer margin for dynamic allocation)
    SystemTable->BootServices->GetMemoryMap(&MapSize, EfiMap, &MapKey, &DescriptorSize, &DescriptorVersion);
    MapSize += 4096; 
    UINT64 EstimatedEntryCount = MapSize / DescriptorSize;

    // 2. Allocate buffers PRIOR to fetching the final map to avoid MapKey invalidation
    SystemTable->BootServices->AllocatePool(2, MapSize, (void**)&EfiMap);
    
    MemoryDescriptor* UniversalMap = 0;
    SystemTable->BootServices->AllocatePool(2, EstimatedEntryCount * sizeof(MemoryDescriptor), (void**)&UniversalMap);
    
    // 3. Fetch definitive system memory layout and MapKey required for handoff
    SystemTable->BootServices->GetMemoryMap(&MapSize, EfiMap, &MapKey, &DescriptorSize, &DescriptorVersion);

    // Calculate exact entry count returned from firmware
    UINT64 EntryCount = MapSize / DescriptorSize;
    
    boot_info->MemoryMap.DescriptorsAddress = (UINT64)UniversalMap;
    boot_info->MemoryMap.DescriptorCount    = EntryCount;
    EFI_Print(SystemTable, L"[OK] Memory Map generated and Universal Map allocated.\r\n");

    // ==========================================================================
    // STEP 4: TERMINATE BOOT SERVICES & KERNEL HANDOFF
    // ==========================================================================
    EFI_Print(SystemTable, L">>> Terminating UEFI Boot Services. Starting the Kernel. <<<\r\n");
    
    // Shut down UEFI firmware services
    Status = SystemTable->BootServices->ExitBootServices(ImageHandle, MapKey);
    if (EFI_ERROR(Status)) {
        // Fallback retry if firmware timer interrupts modified the memory map layout
        SystemTable->BootServices->GetMemoryMap(&MapSize, EfiMap, &MapKey, &DescriptorSize, &DescriptorVersion);
        Status = SystemTable->BootServices->ExitBootServices(ImageHandle, MapKey);
        if (EFI_ERROR(Status)) {
            while(1) CPU_HALT(); // Fatal handoff failure
        }
    }

    // --------------------------------------------------------------------------
    // FIRMWARE RENDERED INACTIVE: NO CONSOLE OR BOOT SERVICES AVAILABLE BEYOND THIS POINT
    // --------------------------------------------------------------------------

    // Translate firmware memory map descriptors to architecture-agnostic OS descriptors
    for (UINT64 i = 0; i < EntryCount; i++) {
        EFI_MEMORY_DESCRIPTOR* EfiDesc = (EFI_MEMORY_DESCRIPTOR*)((UINT8*)EfiMap + (i * DescriptorSize));
        UniversalMap[i].PhysicalStart = EfiDesc->PhysicalStart;
        UniversalMap[i].NumberOfPages = EfiDesc->NumberOfPages;
        UniversalMap[i].Type          = TranslateMemoryType(EfiDesc->Type);
    }

    // Define function pointer type matching target kernel signature and ABI
    typedef void (KERNEL_ABI *KernelEntryPoint)(BootInfo*);
    KernelEntryPoint _start = (KernelEntryPoint)ElfHeader->e_entry;

    // Jump to kernel entry point passing Universal BootInfo address
    _start(boot_info);

    // Failsafe halt loop in case the kernel main loop unexpectedly exits
    while (1) {
        CPU_DISABLE_INTERRUPTS_AND_HALT();
    }

    return 0;
}