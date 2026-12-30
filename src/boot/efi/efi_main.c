// File: ./src/boot/efi/efi_main.c
// ==============================================================================
// Bare-Metal UEFI Bootloader Implementation
// Target:      64-bit UEFI Environment (x86_64 / ARM64)
// Description: Initializes hardware, loads higher-half kernel ELF binary from
//              disk, extracts system configuration, translates memory map, exits
//              boot services, builds Identity + HHDM + Higher-Half page tables,
//              and transfers control to kernel entry point.
// ==============================================================================

#include <efi_internal.h>
#include <elf.h>
#include <bootinfo.h>

// ==============================================================================
// 1. ARCHITECTURE-SPECIFIC MACROS AND CONFIGURATION
// ==============================================================================
// Defines uniform macros for CPU execution suspension, interrupt masking, calling
// conventions, virtual address layout, and target filenames.

#if defined(__x86_64__) || defined(_M_X64)
    // Executes x86 halt instruction to suspend CPU execution until the next interrupt.
    #define CPU_HALT() __asm__ __volatile__("hlt")

    // Disables hardware interrupts via 'cli' and halts the CPU for unrecoverable errors.
    #define CPU_DISABLE_INTERRUPTS_AND_HALT() __asm__ __volatile__("cli; hlt")

    // Expected ELF64 machine identifier for x86_64 kernels.
    #define KERNEL_EXPECTED_MACHINE EM_X86_64

    // Filename of the target kernel binary located on the FAT partition.
    #define KERNEL_FILE_NAME L"KRNL64.ELF"

#elif defined(__aarch64__) || defined(_M_ARM64)
    // Executes ARM Wait For Interrupt instruction to suspend CPU execution.
    #define CPU_HALT() __asm__ __volatile__("wfi")

    // Masks asynchronous exceptions via DAIF register and enters WFI state.
    #define CPU_DISABLE_INTERRUPTS_AND_HALT() __asm__ __volatile__("msr daifset, #0xf; wfi")

    // Expected ELF64 machine identifier for AArch64 kernels.
    #define KERNEL_EXPECTED_MACHINE EM_AARCH64

    // Filename of the target kernel binary located on the FAT partition.
    #define KERNEL_FILE_NAME L"KRNL64.ELF"
#else
    #error "Unsupported UEFI architecture."
#endif

// Higher-half virtual memory layout (48-bit VA; shared by x86_64 and AArch64).
#define HHDM_OFFSET             0xFFFF800000000000ULL
#define KERNEL_HH_BASE          0xFFFFFFFF80000000ULL
#define KERNEL_HH_LIMIT         0xFFFFFFFFFFFFF000ULL

// UEFI AllocatePages allocation type constants.
#define EFI_ALLOCATE_ANY_PAGES  0

// UEFI memory type numeric constants (used explicitly to avoid header gaps).
#define EFI_MEMORY_MMIO         11
#define EFI_MEMORY_MMIO_PORT    12

// UEFI GOP PixelFormat enumeration values (UEFI Spec EFI_GRAPHICS_PIXEL_FORMAT).
#define EFI_PIXEL_RGBX_32       0
#define EFI_PIXEL_BGRX_32       1
#define EFI_PIXEL_BITMASK       2
#define EFI_PIXEL_BLT_ONLY      3

// Pre-ExitBootServices allocations (reclaimed later by kernel PMM as MEM_BOOTLOADER).
#define PAGE_TABLE_POOL_PAGES   256ULL   // 1 MB bump-allocated page table pool
#define KERNEL_STACK_PAGES      16ULL    // 64 KB initial higher-half kernel stack

// AArch64 MAIR_EL1 attribute indices (configured during handoff).
#define AA64_ATTR_DEVICE        0ULL     // 0x00: Device-nGnRnE (MMIO)
#define AA64_ATTR_NORMAL_WB     1ULL     // 0xFF: Normal Outer/Inner WB RW-Allocate (RAM)
#define AA64_ATTR_NORMAL_NC     2ULL     // 0x44: Normal Outer/Inner Non-Cacheable (GOP)


// ==============================================================================
// 2. GLOBAL UEFI PROTOCOL GUID DEFINITIONS & BOOTSTRAP ALLOCATOR STATE
// ==============================================================================
// Instance definitions of 128-bit GUIDs required to locate firmware protocols.

EFI_GUID gEfiLoadedImageProtocolGuid      = EFI_LOADED_IMAGE_PROTOCOL_GUID;
EFI_GUID gEfiSimpleFileSystemProtocolGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
EFI_GUID gEfiGraphicsOutputProtocolGuid   = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
EFI_GUID gEfiFileInfoId                   = EFI_FILE_INFO_ID;
EFI_GUID gAcpi20TableGuid                 = ACPI_20_TABLE_GUID;

// Simple bump allocator for page tables (used after ExitBootServices).
static UINT64 gPageTablePoolBase = 0;
static UINT64 gPageTablePoolUsed = 0;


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

// Translates UEFI GOP pixel format descriptors into universal PixelFormat values.
static UINT32 TranslateGopPixelFormat(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info) {
    switch (Info->PixelFormat) {
        case EFI_PIXEL_RGBX_32:
            return FB_FORMAT_RGBX32;
        case EFI_PIXEL_BGRX_32:
            return FB_FORMAT_BGRX32;
        case EFI_PIXEL_BITMASK:
            if (Info->PixelInformation[0] == 0x000000FF &&
                Info->PixelInformation[1] == 0x0000FF00 &&
                Info->PixelInformation[2] == 0x00FF0000) {
                return FB_FORMAT_RGBX32;
            }
            if (Info->PixelInformation[0] == 0x00FF0000 &&
                Info->PixelInformation[1] == 0x0000FF00 &&
                Info->PixelInformation[2] == 0x000000FF) {
                return FB_FORMAT_BGRX32;
            }
            return FB_FORMAT_UNKNOWN;
        default:
            return FB_FORMAT_UNKNOWN;
    }
}

// Allocates a single zero-initialized 4 KB page from the pre-allocated pool.
static UINT64 AllocPageTable(void) {
    if (gPageTablePoolUsed >= PAGE_TABLE_POOL_PAGES) {
        while (1) CPU_DISABLE_INTERRUPTS_AND_HALT();
    }
    UINT64 Page = gPageTablePoolBase + (gPageTablePoolUsed * 0x1000ULL);
    gPageTablePoolUsed++;
    EFI_Memset((void*)Page, 0, 0x1000ULL);
    return Page;
}


// ==============================================================================
// 4. ARCHITECTURE-SPECIFIC PAGING & HANDOFF
// ==============================================================================

#if defined(__x86_64__) || defined(_M_X64)

#define X64_PTE_PRESENT  (1ULL << 0)
#define X64_PTE_WRITABLE (1ULL << 1)
#define X64_PTE_HUGE     (1ULL << 7)
#define X64_ADDR_MASK    0x000FFFFFFFFFF000ULL

// Maps a 2 MB physical block into both Identity (PML4[0..254]) and HHDM (PML4[256..510]),
// sharing PD tables between both halves to minimize page table pool usage.
static void Map2MB_X64(UINT64 *Pml4, UINT64 Phys) {
    UINT64 AlignedPhys = Phys & ~0x1FFFFFULL;
    UINT64 L0Idx = (AlignedPhys >> 39) & 0x1FFULL;
    UINT64 L1Idx = (AlignedPhys >> 30) & 0x1FFULL;
    UINT64 L2Idx = (AlignedPhys >> 21) & 0x1FFULL;

    // Reserve PML4[255] and PML4[511] (kernel region).
    if (L0Idx >= 255ULL) return;

    UINT64 *PdptLow;
    UINT64 *PdptHhdm;
    if ((Pml4[L0Idx] & X64_PTE_PRESENT) == 0) {
        UINT64 PdptLowPhys  = AllocPageTable();
        UINT64 PdptHhdmPhys = AllocPageTable();
        Pml4[L0Idx]          = PdptLowPhys  | X64_PTE_PRESENT | X64_PTE_WRITABLE;
        Pml4[256ULL + L0Idx] = PdptHhdmPhys | X64_PTE_PRESENT | X64_PTE_WRITABLE;
    }
    PdptLow  = (UINT64*)(Pml4[L0Idx] & X64_ADDR_MASK);
    PdptHhdm = (UINT64*)(Pml4[256ULL + L0Idx] & X64_ADDR_MASK);

    UINT64 *Pd;
    if ((PdptLow[L1Idx] & X64_PTE_PRESENT) == 0) {
        UINT64 PdPhys = AllocPageTable();
        UINT64 Entry  = PdPhys | X64_PTE_PRESENT | X64_PTE_WRITABLE;
        PdptLow[L1Idx]  = Entry;
        PdptHhdm[L1Idx] = Entry;
    }
    Pd = (UINT64*)(PdptLow[L1Idx] & X64_ADDR_MASK);

    if ((Pd[L2Idx] & X64_PTE_PRESENT) == 0) {
        Pd[L2Idx] = AlignedPhys | X64_PTE_PRESENT | X64_PTE_WRITABLE | X64_PTE_HUGE;
    }
}

// Maps every 2 MB chunk overlapping [Start, Start + Size) in Identity + HHDM.
static void MapRange2MB_X64(UINT64 *Pml4, UINT64 Start, UINT64 Size) {
    if (Size == 0) return;
    UINT64 Curr = Start & ~0x1FFFFFULL;
    UINT64 End  = Start + Size;
    if (End < Start) End = ~0ULL;

    while (Curr < End) {
        Map2MB_X64(Pml4, Curr);
        if (Curr > (~0ULL - 0x200000ULL)) break;
        Curr += 0x200000ULL;
    }
}

// Maps a single 4 KB kernel page into the higher-half region (PML4[511]).
// Uses RW bootstrap attributes; the kernel VMM refines RO/NX permissions later.
static void Map4KB_X64(UINT64 *Pml4, UINT64 Virt, UINT64 Phys) {
    UINT64 L0Idx = (Virt >> 39) & 0x1FFULL;
    UINT64 L1Idx = (Virt >> 30) & 0x1FFULL;
    UINT64 L2Idx = (Virt >> 21) & 0x1FFULL;
    UINT64 L3Idx = (Virt >> 12) & 0x1FFULL;

    UINT64 *Table = Pml4;
    UINT64 Indices[3] = { L0Idx, L1Idx, L2Idx };
    for (int Level = 0; Level < 3; Level++) {
        UINT64 Idx = Indices[Level];
        if ((Table[Idx] & X64_PTE_PRESENT) == 0) {
            UINT64 NextPhys = AllocPageTable();
            Table[Idx] = NextPhys | X64_PTE_PRESENT | X64_PTE_WRITABLE;
        }
        Table = (UINT64*)(Table[Idx] & X64_ADDR_MASK);
    }

    Table[L3Idx] = (Phys & X64_ADDR_MASK) | X64_PTE_PRESENT | X64_PTE_WRITABLE;
}

// Switches CR3 to the newly built 4-level page tables, moves RSP to the higher-half
// bootstrap stack, and enters the kernel via System V AMD64 ABI (RSP % 16 == 8).
__attribute__((noinline, noreturn))
static void SwitchToHigherHalfX64(UINT64 Pml4Phys, UINT64 StackTopVirt,
                                  UINT64 BootInfoVirt, UINT64 EntryPoint) {
    register UINT64 r_cr3   __asm__("r8")  = Pml4Phys;
    register UINT64 r_stack __asm__("r9")  = StackTopVirt;
    register UINT64 r_info  __asm__("r10") = BootInfoVirt;
    register UINT64 r_entry __asm__("r11") = EntryPoint;

    __asm__ __volatile__(
        "cli\n\t"
        "mov %%cr4, %%rax\n\t"
        "and $-129, %%rax\n\t"      // Clear CR4.PGE (bit 7) to drop global TLB entries
        "mov %%rax, %%cr4\n\t"
        "mov %%r8, %%cr3\n\t"
        "mov %%r9, %%rsp\n\t"
        "mov %%r10, %%rdi\n\t"      // 1st argument in RDI (System V AMD64 ABI)
        "xor %%rbp, %%rbp\n\t"
        "call *%%r11\n\t"           // Push 8-byte return address to satisfy RSP % 16 == 8
        "1: cli\n\t"
        "hlt\n\t"
        "jmp 1b\n\t"
        :
        : "r"(r_cr3), "r"(r_stack), "r"(r_info), "r"(r_entry)
        : "rax", "rdi", "rbp", "memory"
    );
    __builtin_unreachable();
}

#elif defined(__aarch64__) || defined(_M_ARM64)

#define AA64_DESC_VALID     (1ULL << 0)
#define AA64_DESC_TABLE     (1ULL << 1)     // L0/L1/L2 table or L3 page descriptor
#define AA64_DESC_AF        (1ULL << 10)    // Access Flag (mandatory)
#define AA64_DESC_SH_OUTER  (2ULL << 8)     // Outer Shareable (Device memory)
#define AA64_DESC_SH_INNER  (3ULL << 8)     // Inner Shareable (Normal memory)
#define AA64_DESC_PXN       (1ULL << 53)    // Privileged Execute Never
#define AA64_DESC_UXN       (1ULL << 54)    // Unprivileged Execute Never
#define AA64_ADDR_MASK      0x0000FFFFFFFFF000ULL

// Synchronizes Data Cache (D-Cache) and Instruction Cache (I-Cache) to PoU.
static void FlushInstructionCache(void* Address, UINTN Length) {
    if (Length == 0) return;
    UINTN ctr_el0;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr_el0));

    UINTN d_stride = 4ULL << ((ctr_el0 >> 16) & 0xF);
    UINTN i_stride = 4ULL << (ctr_el0 & 0xF);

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

// Cleans Data Cache by Virtual Address to Point of Coherency (PoC) so hardware
// table walks and post-MMU-reset reads observe freshly written data in RAM.
static void CleanDataCacheToPoC(void* Address, UINTN Length) {
    if (Length == 0) return;
    UINTN ctr_el0;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr_el0));

    UINTN d_stride = 4ULL << ((ctr_el0 >> 16) & 0xF);
    UINTN start = (UINTN)Address;
    UINTN end = start + Length;
    UINTN addr = start & ~(d_stride - 1);
    for (; addr < end; addr += d_stride) {
        __asm__ __volatile__("dc cvac, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__("dsb sy" : : : "memory");
}

// Maps a 2 MB block into both TTBR0_EL1 (Identity) and TTBR1_EL1 (HHDM),
// sharing L2 tables between both translation regimes.
static void Map2MB_AA64(UINT64 *L0Low, UINT64 *L0Hhdm, UINT64 Phys, UINT64 AttrIdx, UINT8 NoExec) {
    UINT64 AlignedPhys = Phys & ~0x1FFFFFULL;
    UINT64 L0Idx = (AlignedPhys >> 39) & 0x1FFULL;
    UINT64 L1Idx = (AlignedPhys >> 30) & 0x1FFULL;
    UINT64 L2Idx = (AlignedPhys >> 21) & 0x1FFULL;

    // Reserve L0Hhdm[255] and L0Hhdm[511] (kernel region).
    if (L0Idx >= 255ULL) return;

    UINT64 *L1Low;
    UINT64 *L1Hhdm;
    if ((L0Low[L0Idx] & AA64_DESC_VALID) == 0) {
        UINT64 L1LowPhys  = AllocPageTable();
        UINT64 L1HhdmPhys = AllocPageTable();
        L0Low[L0Idx]          = L1LowPhys  | AA64_DESC_VALID | AA64_DESC_TABLE;
        L0Hhdm[256ULL + L0Idx] = L1HhdmPhys | AA64_DESC_VALID | AA64_DESC_TABLE;
    }
    L1Low  = (UINT64*)(L0Low[L0Idx] & AA64_ADDR_MASK);
    L1Hhdm = (UINT64*)(L0Hhdm[256ULL + L0Idx] & AA64_ADDR_MASK);

    UINT64 *L2;
    if ((L1Low[L1Idx] & AA64_DESC_VALID) == 0) {
        UINT64 L2Phys = AllocPageTable();
        UINT64 Entry  = L2Phys | AA64_DESC_VALID | AA64_DESC_TABLE;
        L1Low[L1Idx]  = Entry;
        L1Hhdm[L1Idx] = Entry;
    }
    L2 = (UINT64*)(L1Low[L1Idx] & AA64_ADDR_MASK);

    if ((L2[L2Idx] & AA64_DESC_VALID) == 0) {
        UINT64 Sh   = (AttrIdx == AA64_ATTR_DEVICE) ? AA64_DESC_SH_OUTER : AA64_DESC_SH_INNER;
        UINT64 Exec = NoExec ? (AA64_DESC_PXN | AA64_DESC_UXN) : AA64_DESC_UXN;
        // L2 2 MB Block descriptor has bits [1:0] = 0b01 (VALID without TABLE).
        L2[L2Idx] = AlignedPhys | Exec | AA64_DESC_AF | Sh | (AttrIdx << 2) | AA64_DESC_VALID;
    }
}

static void MapRange2MB_AA64(UINT64 *L0Low, UINT64 *L0Hhdm, UINT64 Start, UINT64 Size,
                             UINT64 AttrIdx, UINT8 NoExec) {
    if (Size == 0) return;
    UINT64 Curr = Start & ~0x1FFFFFULL;
    UINT64 End  = Start + Size;
    if (End < Start) End = ~0ULL;

    while (Curr < End) {
        Map2MB_AA64(L0Low, L0Hhdm, Curr, AttrIdx, NoExec);
        if (Curr > (~0ULL - 0x200000ULL)) break;
        Curr += 0x200000ULL;
    }
}

// Maps a single 4 KB kernel page into TTBR1_EL1 (L0[511]).
// Uses Normal WB, EL1 RW, UXN=1, PXN=0; the kernel VMM refines permissions later.
static void Map4KB_AA64(UINT64 *L0Hhdm, UINT64 Virt, UINT64 Phys) {
    UINT64 L0Idx = (Virt >> 39) & 0x1FFULL;
    UINT64 L1Idx = (Virt >> 30) & 0x1FFULL;
    UINT64 L2Idx = (Virt >> 21) & 0x1FFULL;
    UINT64 L3Idx = (Virt >> 12) & 0x1FFULL;

    UINT64 *Table = L0Hhdm;
    UINT64 Indices[3] = { L0Idx, L1Idx, L2Idx };
    for (int Level = 0; Level < 3; Level++) {
        UINT64 Idx = Indices[Level];
        if ((Table[Idx] & AA64_DESC_VALID) == 0) {
            UINT64 NextPhys = AllocPageTable();
            Table[Idx] = NextPhys | AA64_DESC_VALID | AA64_DESC_TABLE;
        }
        Table = (UINT64*)(Table[Idx] & AA64_ADDR_MASK);
    }

    // L3 4 KB Page descriptor has bits [1:0] = 0b11 (VALID | TABLE).
    Table[L3Idx] = (Phys & AA64_ADDR_MASK)
                 | AA64_DESC_UXN
                 | AA64_DESC_AF
                 | AA64_DESC_SH_INNER
                 | (AA64_ATTR_NORMAL_WB << 2)
                 | AA64_DESC_VALID
                 | AA64_DESC_TABLE;
}

// Replaces UEFI EL1 translation tables with jOS Identity + HHDM + Higher-Half tables
// and jumps to the kernel entry point with X0 and SP in the higher half.
__attribute__((noinline, noreturn))
static void SwitchToHigherHalfAA64(UINT64 Ttbr0, UINT64 Ttbr1, UINT64 Tcr, UINT64 Mair,
                                   UINT64 EntryPoint, UINT64 BootInfoVirt, UINT64 StackTopVirt) {
    register UINT64 r_ttbr0 __asm__("x0") = Ttbr0;
    register UINT64 r_ttbr1 __asm__("x1") = Ttbr1;
    register UINT64 r_tcr   __asm__("x2") = Tcr;
    register UINT64 r_mair  __asm__("x3") = Mair;
    register UINT64 r_entry __asm__("x4") = EntryPoint;
    register UINT64 r_info  __asm__("x5") = BootInfoVirt;
    register UINT64 r_stack __asm__("x6") = StackTopVirt;

    __asm__ __volatile__(
        "msr daifset, #0xf\n\t"     // Mask all asynchronous interrupts
        "dsb sy\n\t"
        "isb\n\t"
        "mrs x9, sctlr_el1\n\t"
        "bic x9, x9, #(1 << 0)\n\t" // M = 0 (disable MMU)
        "bic x9, x9, #(1 << 2)\n\t" // C = 0 (disable D-cache)
        "bic x9, x9, #(1 << 12)\n\t"// I = 0 (disable I-cache)
        "msr sctlr_el1, x9\n\t"
        "isb\n\t"
        "msr mair_el1, x3\n\t"
        "msr tcr_el1, x2\n\t"
        "msr ttbr0_el1, x0\n\t"
        "msr ttbr1_el1, x1\n\t"
        "isb\n\t"
        "tlbi vmalle1\n\t"
        "dsb sy\n\t"
        "isb\n\t"
        "ic iallu\n\t"
        "dsb sy\n\t"
        "isb\n\t"
        "orr x9, x9, #(1 << 0)\n\t" // M = 1 (enable MMU)
        "orr x9, x9, #(1 << 2)\n\t" // C = 1 (enable D-cache)
        "orr x9, x9, #(1 << 12)\n\t"// I = 1 (enable I-cache)
        "msr sctlr_el1, x9\n\t"
        "isb\n\t"
        "mov sp, x6\n\t"            // 16-byte aligned higher-half kernel stack
        "mov x0, x5\n\t"            // 1st argument in X0 (AAPCS64)
        "br x4\n\t"
        :
        : "r"(r_ttbr0), "r"(r_ttbr1), "r"(r_tcr), "r"(r_mair),
          "r"(r_entry), "r"(r_info), "r"(r_stack)
        : "x9", "memory"
    );
    __builtin_unreachable();
}

#endif


// ==============================================================================
// 5. MAIN BOOTLOADER ENTRY POINT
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
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage = 0;
    EFI_STATUS Status = SystemTable->BootServices->HandleProtocol(
        ImageHandle, &gEfiLoadedImageProtocolGuid, (void**)&LoadedImage);
    if (EFI_ERROR(Status) || !LoadedImage) {
        EFI_Print(SystemTable, L"[FAIL] Could not get Loaded Image Protocol.\r\n");
        while (1) CPU_HALT();
    }

    // Locate the File System Protocol on the physical device we booted from
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* FileSystem = 0;
    Status = SystemTable->BootServices->HandleProtocol(
        LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&FileSystem);
    if (EFI_ERROR(Status) || !FileSystem) {
        EFI_Print(SystemTable, L"[FAIL] Could not get Simple File System Protocol.\r\n");
        while (1) CPU_HALT();
    }

    // Mount and open root volume
    EFI_FILE_PROTOCOL* RootDir = 0;
    Status = FileSystem->OpenVolume(FileSystem, &RootDir);
    if (EFI_ERROR(Status) || !RootDir) {
        EFI_Print(SystemTable, L"[FAIL] Could not open root volume.\r\n");
        while (1) CPU_HALT();
    }
    EFI_Print(SystemTable, L"[OK] Volume opened successfully.\r\n");

    // Open target kernel ELF executable
    EFI_FILE_PROTOCOL* KernelFile = 0;
    Status = RootDir->Open(RootDir, &KernelFile, KERNEL_FILE_NAME, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(Status) || !KernelFile) {
        EFI_Print(SystemTable, L"[FAIL] Kernel ELF not found on the boot partition!\r\n");
        while (1) CPU_HALT();
    }
    EFI_Print(SystemTable, L"[OK] Kernel file located.\r\n");

    // Query exact file size to allocate precise buffer space
    UINTN FileInfoSize = 0;
    EFI_FILE_INFO* FileInfo = 0;
    KernelFile->GetInfo(KernelFile, &gEfiFileInfoId, &FileInfoSize, 0);
    if (FileInfoSize == 0) {
        EFI_Print(SystemTable, L"[FAIL] Could not query Kernel file info size.\r\n");
        while (1) CPU_HALT();
    }

    Status = SystemTable->BootServices->AllocatePool(EfiLoaderData, FileInfoSize, (void**)&FileInfo);
    if (EFI_ERROR(Status) || !FileInfo) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate memory for file info.\r\n");
        while (1) CPU_HALT();
    }

    Status = KernelFile->GetInfo(KernelFile, &gEfiFileInfoId, &FileInfoSize, FileInfo);
    if (EFI_ERROR(Status)) {
        EFI_Print(SystemTable, L"[FAIL] Could not read Kernel file info.\r\n");
        while (1) CPU_HALT();
    }

    UINTN BufferSize = FileInfo->FileSize;
    SystemTable->BootServices->FreePool(FileInfo);

    // Allocate pool memory and load entire ELF file into RAM
    void* FileBuffer = 0;
    Status = SystemTable->BootServices->AllocatePool(EfiLoaderData, BufferSize, &FileBuffer);
    if (EFI_ERROR(Status) || !FileBuffer) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate buffer for Kernel ELF.\r\n");
        while (1) CPU_HALT();
    }

    UINTN ReadSize = BufferSize;
    Status = KernelFile->Read(KernelFile, &ReadSize, FileBuffer);
    if (EFI_ERROR(Status) || ReadSize != BufferSize) {
        EFI_Print(SystemTable, L"[FAIL] Error reading Kernel ELF into memory.\r\n");
        while (1) CPU_HALT();
    }
    EFI_Print(SystemTable, L"[OK] Kernel loaded into temporary RAM buffer.\r\n");

    // Close file descriptors
    KernelFile->Close(KernelFile);
    RootDir->Close(RootDir);

    // ==========================================================================
    // STEP 2: PARSE ELF HEADERS & RELOCATE INTO CONTIGUOUS PHYSICAL MEMORY
    // ==========================================================================
    EFI_Print(SystemTable, L"[INFO] Step 2: Parsing ELF headers...\r\n");

    if (BufferSize < sizeof(Elf64_Ehdr)) {
        EFI_Print(SystemTable, L"[FAIL] Kernel file is too small to contain an ELF64 header.\r\n");
        while (1) CPU_HALT();
    }

    Elf64_Ehdr* ElfHeader = (Elf64_Ehdr*)FileBuffer;

    // Validate ELF64 magic, class, endianness, version, type, and architecture
    if (ElfHeader->e_ident[EI_MAG0] != ELFMAG0 || ElfHeader->e_ident[EI_MAG1] != ELFMAG1 ||
        ElfHeader->e_ident[EI_MAG2] != ELFMAG2 || ElfHeader->e_ident[EI_MAG3] != ELFMAG3 ||
        ElfHeader->e_ident[EI_CLASS] != ELFCLASS64 ||
        ElfHeader->e_ident[EI_DATA] != ELFDATA2LSB ||
        ElfHeader->e_ident[EI_VERSION] != EV_CURRENT ||
        ElfHeader->e_type != ET_EXEC) {
        EFI_Print(SystemTable, L"[FAIL] Invalid ELF64 executable header.\r\n");
        while (1) CPU_HALT();
    }

    if (ElfHeader->e_machine != KERNEL_EXPECTED_MACHINE) {
        EFI_Print(SystemTable, L"[FAIL] Kernel ELF architecture mismatch.\r\n");
        while (1) CPU_HALT();
    }

    if (ElfHeader->e_phnum == 0 || ElfHeader->e_phentsize < sizeof(Elf64_Phdr) ||
        ElfHeader->e_phoff > BufferSize ||
        ((UINTN)ElfHeader->e_phnum * ElfHeader->e_phentsize) > (BufferSize - ElfHeader->e_phoff)) {
        EFI_Print(SystemTable, L"[FAIL] Invalid ELF64 Program Header table.\r\n");
        while (1) CPU_HALT();
    }

    // Pass 1: compute the higher-half virtual span covering all PT_LOAD segments
    UINT64 KernelVirtBase = ~0ULL;
    UINT64 KernelVirtEnd  = 0;

    for (UINT16 i = 0; i < ElfHeader->e_phnum; i++) {
        Elf64_Phdr* ProgramHeader = (Elf64_Phdr*)(
            (UINT8*)FileBuffer + ElfHeader->e_phoff + ((UINTN)i * ElfHeader->e_phentsize));

        if (ProgramHeader->p_type != PT_LOAD || ProgramHeader->p_memsz == 0) continue;

        if (ProgramHeader->p_filesz > ProgramHeader->p_memsz ||
            ProgramHeader->p_offset > BufferSize ||
            ProgramHeader->p_filesz > (BufferSize - ProgramHeader->p_offset)) {
            EFI_Print(SystemTable, L"[FAIL] Corrupted ELF64 PT_LOAD segment.\r\n");
            while (1) CPU_HALT();
        }

        if (ProgramHeader->p_vaddr < KERNEL_HH_BASE ||
            ProgramHeader->p_memsz > (KERNEL_HH_LIMIT - ProgramHeader->p_vaddr)) {
            EFI_Print(SystemTable, L"[FAIL] Kernel must be linked in higher-half (0xFFFFFFFF80000000+).\r\n");
            while (1) CPU_HALT();
        }

        UINT64 SegStart = ProgramHeader->p_vaddr & ~0xFFFULL;
        UINT64 SegEnd   = (ProgramHeader->p_vaddr + ProgramHeader->p_memsz + 0xFFFULL) & ~0xFFFULL;
        if (SegStart < KernelVirtBase) KernelVirtBase = SegStart;
        if (SegEnd > KernelVirtEnd)    KernelVirtEnd  = SegEnd;
    }

    if (KernelVirtEnd <= KernelVirtBase) {
        EFI_Print(SystemTable, L"[FAIL] No loadable PT_LOAD segments found.\r\n");
        while (1) CPU_HALT();
    }

    EFI_VIRTUAL_ADDRESS EntryPoint = ElfHeader->e_entry;
    if (EntryPoint < KernelVirtBase || EntryPoint >= KernelVirtEnd) {
        EFI_Print(SystemTable, L"[FAIL] Kernel entry point lies outside PT_LOAD range.\r\n");
        while (1) CPU_HALT();
    }

    // Allocate one contiguous physical memory block via AllocateAnyPages (avoids firmware collisions)
    UINTN KernelPages = (KernelVirtEnd - KernelVirtBase) / 0x1000ULL;
    EFI_PHYSICAL_ADDRESS KernelPhysBase = 0;
    Status = SystemTable->BootServices->AllocatePages(
        EFI_ALLOCATE_ANY_PAGES, EfiLoaderCode, KernelPages, &KernelPhysBase);
    if (EFI_ERROR(Status) || KernelPhysBase == 0) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate physical memory for Kernel.\r\n");
        while (1) CPU_HALT();
    }

    // Zero entire kernel span so .bss and inter-segment padding are guaranteed zero
    EFI_Memset((void*)KernelPhysBase, 0, KernelPages * 0x1000ULL);

    // Pass 2: copy PT_LOAD payloads relative to KernelPhysBase
    for (UINT16 i = 0; i < ElfHeader->e_phnum; i++) {
        Elf64_Phdr* ProgramHeader = (Elf64_Phdr*)(
            (UINT8*)FileBuffer + ElfHeader->e_phoff + ((UINTN)i * ElfHeader->e_phentsize));

        if (ProgramHeader->p_type != PT_LOAD || ProgramHeader->p_memsz == 0) continue;

        UINT64 DestPhys = KernelPhysBase + (ProgramHeader->p_vaddr - KernelVirtBase);
        EFI_Memcpy((void*)DestPhys, (UINT8*)FileBuffer + ProgramHeader->p_offset, ProgramHeader->p_filesz);

        #if defined(__aarch64__) || defined(_M_ARM64)
            FlushInstructionCache((void*)DestPhys, ProgramHeader->p_memsz);
        #endif
    }

    EFI_PHYSICAL_ADDRESS KernelPhysEnd = KernelPhysBase + (KernelPages * 0x1000ULL);

    // Temporary ELF staging buffer is no longer needed
    SystemTable->BootServices->FreePool(FileBuffer);
    EFI_Print(SystemTable, L"[OK] Kernel relocated for higher-half mapping.\r\n");

    // ==========================================================================
    // STEP 3: HARDWARE DISCOVERY, BOOTINFO & BOOTSTRAP ALLOCATIONS
    // ==========================================================================
    EFI_Print(SystemTable, L"[INFO] Step 3: Gathering hardware configuration...\r\n");

    BootInfo* boot_info = 0;
    Status = SystemTable->BootServices->AllocatePool(EfiLoaderData, sizeof(BootInfo), (void**)&boot_info);
    if (EFI_ERROR(Status) || !boot_info) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate BootInfo structure.\r\n");
        while (1) CPU_HALT();
    }
    EFI_Memset(boot_info, 0, sizeof(BootInfo));
    boot_info->Version            = JOS_BOOT_VERSION;
    boot_info->Magic              = JOS_BOOT_MAGIC;
    boot_info->HhdmOffset         = HHDM_OFFSET;
    boot_info->KernelPhysicalBase = KernelPhysBase;

    // --- Framebuffer Configuration (GOP) ---
    EFI_GRAPHICS_OUTPUT_PROTOCOL* GOP = 0;
    Status = SystemTable->BootServices->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, 0, (void**)&GOP);
    if (EFI_ERROR(Status) || !GOP || !GOP->Mode || !GOP->Mode->Info) {
        EFI_Print(SystemTable, L"[FAIL] Graphics Output Protocol (GOP) unsupported.\r\n");
        while (1) CPU_HALT();
    }
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* info = GOP->Mode->Info;
    UINT32 format = TranslateGopPixelFormat(info);
    if (format == FB_FORMAT_UNKNOWN || !GOP->Mode->FrameBufferBase ||
        !info->HorizontalResolution || !info->VerticalResolution ||
        info->PixelsPerScanLine < info->HorizontalResolution ||
        info->PixelsPerScanLine > (0xFFFFFFFFU / 4U) ||
        (UINT64)info->PixelsPerScanLine * 4U * info->VerticalResolution >
            GOP->Mode->FrameBufferSize) {
        EFI_Print(SystemTable, L"[FAIL] Unsupported GOP pixel format or dimensions.\r\n");
        while (1) CPU_HALT();
    }

    boot_info->Framebuffer.BaseAddress = (UINT64)GOP->Mode->FrameBufferBase;
    boot_info->Framebuffer.BufferSize  = (UINT64)GOP->Mode->FrameBufferSize;
    boot_info->Framebuffer.Width       = GOP->Mode->Info->HorizontalResolution;
    boot_info->Framebuffer.Height      = GOP->Mode->Info->VerticalResolution;
    boot_info->Framebuffer.Pitch       = GOP->Mode->Info->PixelsPerScanLine * 4;
    boot_info->Framebuffer.Bpp         = 32;
    boot_info->Framebuffer.Format      = format;
    boot_info->Framebuffer.Reserved    = 0;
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

#if defined(__aarch64__) || defined(_M_ARM64)
    // UEFI 2.10 section 4.6.1. QEMU virt can provide the MMIO transport
    // list through its devicetree. Keep the pointer only if the final
    // memory map below covers the complete blob in ordinary memory.
    EFI_GUID dtbGuid = {0xb1b621d5, 0xf19c, 0x41a5,
                        {0x83,0x0b,0xd9,0x15,0x2c,0x69,0xaa,0xe0}};
    UINT64 dtb = 0;
    for (UINTN i = 0; i < SystemTable->NumberOfTableEntries; i++) {
        if (CompareGuid(&SystemTable->ConfigurationTable[i].VendorGuid, &dtbGuid)) {
            dtb = (UINT64)SystemTable->ConfigurationTable[i].VendorTable;
            break;
        }
    }
#endif

    // --- UEFI Runtime Services Pass-Through ---
    boot_info->RuntimeServices = (UINT64)SystemTable->RuntimeServices;

    // --- Pre-allocate Page Table Pool & Higher-Half Kernel Stack ---
    Status = SystemTable->BootServices->AllocatePages(
        EFI_ALLOCATE_ANY_PAGES, EfiLoaderData, PAGE_TABLE_POOL_PAGES, &gPageTablePoolBase);
    if (EFI_ERROR(Status) || gPageTablePoolBase == 0) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate page table pool.\r\n");
        while (1) CPU_HALT();
    }
    gPageTablePoolUsed = 0;

    EFI_PHYSICAL_ADDRESS KernelStackBase = 0;
    Status = SystemTable->BootServices->AllocatePages(
        EFI_ALLOCATE_ANY_PAGES, EfiLoaderData, KERNEL_STACK_PAGES, &KernelStackBase);
    if (EFI_ERROR(Status) || KernelStackBase == 0) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate higher-half kernel stack.\r\n");
        while (1) CPU_HALT();
    }
    EFI_Memset((void*)KernelStackBase, 0, KERNEL_STACK_PAGES * 0x1000ULL);
    EFI_Print(SystemTable, L"[OK] Page table pool and kernel stack reserved.\r\n");

    // --- UEFI Memory Map Buffer Preparation ---
    EFI_Print(SystemTable, L"[INFO] Generating UEFI Memory Map...\r\n");
    UINTN MapSize = 0, BufferMapSize = 0, MapKey = 0, DescriptorSize = 0;
    UINT32 DescriptorVersion = 0;
    EFI_MEMORY_DESCRIPTOR* EfiMap = 0;

    // 1. Fetch initial memory map size requirements (adding buffer margin for dynamic allocation)
    SystemTable->BootServices->GetMemoryMap(&MapSize, EfiMap, &MapKey, &DescriptorSize, &DescriptorVersion);
    if (DescriptorSize < sizeof(EFI_MEMORY_DESCRIPTOR)) {
        EFI_Print(SystemTable, L"[FAIL] Invalid UEFI memory descriptor size.\r\n");
        while (1) CPU_HALT();
    }
    MapSize += 4096;
    BufferMapSize = MapSize;
    UINT64 EstimatedEntryCount = BufferMapSize / DescriptorSize;

    // 2. Allocate buffers PRIOR to fetching the final map to avoid MapKey invalidation
    Status = SystemTable->BootServices->AllocatePool(EfiLoaderData, BufferMapSize, (void**)&EfiMap);
    if (EFI_ERROR(Status) || !EfiMap) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate UEFI Memory Map buffer.\r\n");
        while (1) CPU_HALT();
    }

    MemoryDescriptor* UniversalMap = 0;
    Status = SystemTable->BootServices->AllocatePool(
        EfiLoaderData, EstimatedEntryCount * sizeof(MemoryDescriptor), (void**)&UniversalMap);
    if (EFI_ERROR(Status) || !UniversalMap) {
        EFI_Print(SystemTable, L"[FAIL] Could not allocate Universal Memory Map buffer.\r\n");
        while (1) CPU_HALT();
    }

    // ==========================================================================
    // STEP 4: TERMINATE BOOT SERVICES, BUILD PAGE TABLES & KERNEL HANDOFF
    // ==========================================================================
    // Print final status BEFORE acquiring the final MapKey, since ConsoleOut
    // may allocate memory internally and invalidate the memory map.
    EFI_Print(SystemTable, L">>> Terminating UEFI Boot Services. Starting the Kernel. <<<\r\n");

    // 3. Fetch definitive system memory layout and MapKey required for handoff
    MapSize = BufferMapSize;
    Status = SystemTable->BootServices->GetMemoryMap(&MapSize, EfiMap, &MapKey, &DescriptorSize, &DescriptorVersion);
    if (EFI_ERROR(Status)) {
        while (1) CPU_HALT();
    }

    UINT64 EntryCount = MapSize / DescriptorSize;
    if (EntryCount > EstimatedEntryCount) {
        while (1) CPU_HALT();
    }

    boot_info->MemoryMap.DescriptorsAddress = (UINT64)UniversalMap;
    boot_info->MemoryMap.DescriptorCount    = EntryCount;

    // Shut down UEFI firmware services
    Status = SystemTable->BootServices->ExitBootServices(ImageHandle, MapKey);
    if (EFI_ERROR(Status)) {
        // Fallback retry if firmware timer interrupts modified the memory map layout
        MapSize = BufferMapSize;
        Status = SystemTable->BootServices->GetMemoryMap(&MapSize, EfiMap, &MapKey, &DescriptorSize, &DescriptorVersion);
        if (EFI_ERROR(Status)) {
            while (1) CPU_HALT();
        }

        EntryCount = MapSize / DescriptorSize;
        if (EntryCount > EstimatedEntryCount) {
            while (1) CPU_HALT();
        }
        boot_info->MemoryMap.DescriptorCount = EntryCount;

        Status = SystemTable->BootServices->ExitBootServices(ImageHandle, MapKey);
        if (EFI_ERROR(Status)) {
            while (1) CPU_HALT(); // Fatal handoff failure
        }
    }

    // --------------------------------------------------------------------------
    // FIRMWARE RENDERED INACTIVE: NO CONSOLE OR BOOT SERVICES AVAILABLE BEYOND THIS POINT
    // --------------------------------------------------------------------------

    // Translate firmware memory map descriptors to architecture-agnostic OS descriptors
    for (UINT64 i = 0; i < EntryCount; i++) {
        EFI_MEMORY_DESCRIPTOR* EfiDesc = (EFI_MEMORY_DESCRIPTOR*)((UINT8*)EfiMap + (i * DescriptorSize));
        UINT32 MemType = TranslateMemoryType(EfiDesc->Type);

        // Protect the allocated kernel image from being reclaimed as MEM_BOOTLOADER
        UINT64 DescEnd = EfiDesc->PhysicalStart + (EfiDesc->NumberOfPages * 0x1000ULL);
        if (EfiDesc->Type == EfiLoaderCode &&
            EfiDesc->PhysicalStart < KernelPhysEnd && DescEnd > KernelPhysBase) {
            MemType = MEM_KERNEL;
        }

        UniversalMap[i].PhysicalStart = EfiDesc->PhysicalStart;
        UniversalMap[i].NumberOfPages = EfiDesc->NumberOfPages;
        UniversalMap[i].Type          = MemType;
        UniversalMap[i].Reserved      = 0;
    }

    UINT64 BootInfoVirt = HHDM_OFFSET + (UINT64)boot_info;
    UINT64 StackTopVirt = HHDM_OFFSET + KernelStackBase + (KERNEL_STACK_PAGES * 0x1000ULL);

    #if defined(__x86_64__) || defined(_M_X64)
        UINT64 Pml4Phys = AllocPageTable();
        UINT64 *Pml4 = (UINT64*)Pml4Phys;

        // Always map the first 4 GB (covers RAM, legacy VGA, APIC/IOAPIC, and low PCI MMIO).
        MapRange2MB_X64(Pml4, 0, 0x100000000ULL);

        // Map all firmware descriptors (captures RAM and MMIO >= 4 GB).
        for (UINT64 i = 0; i < EntryCount; i++) {
            EFI_MEMORY_DESCRIPTOR* EfiDesc = (EFI_MEMORY_DESCRIPTOR*)((UINT8*)EfiMap + (i * DescriptorSize));
            MapRange2MB_X64(Pml4, EfiDesc->PhysicalStart, EfiDesc->NumberOfPages * 0x1000ULL);
        }

        // Explicitly ensure GOP framebuffer and bootstrap structures are mapped.
        if (boot_info->Framebuffer.BaseAddress && boot_info->Framebuffer.BufferSize) {
            MapRange2MB_X64(Pml4, boot_info->Framebuffer.BaseAddress, boot_info->Framebuffer.BufferSize);
        }
        MapRange2MB_X64(Pml4, KernelPhysBase, KernelPages * 0x1000ULL);
        MapRange2MB_X64(Pml4, gPageTablePoolBase, PAGE_TABLE_POOL_PAGES * 0x1000ULL);
        MapRange2MB_X64(Pml4, KernelStackBase, KERNEL_STACK_PAGES * 0x1000ULL);
        MapRange2MB_X64(Pml4, (UINT64)boot_info, sizeof(BootInfo));
        MapRange2MB_X64(Pml4, (UINT64)UniversalMap, EntryCount * sizeof(MemoryDescriptor));
        if (boot_info->RsdpAddress) {
            MapRange2MB_X64(Pml4, boot_info->RsdpAddress, 0x1000ULL);
        }

        // Map kernel virtual span at 4 KB granularity under PML4[511].
        for (UINT64 Offset = 0; Offset < (KernelVirtEnd - KernelVirtBase); Offset += 0x1000ULL) {
            Map4KB_X64(Pml4, KernelVirtBase + Offset, KernelPhysBase + Offset);
        }

        SwitchToHigherHalfX64(Pml4Phys, StackTopVirt, BootInfoVirt, EntryPoint);

    #elif defined(__aarch64__) || defined(_M_ARM64)
        // Confirm execution is at EL1 (AAVMF/QEMU virt always enters EFI apps at EL1).
        UINT64 CurrentEl;
        __asm__ __volatile__("mrs %0, CurrentEL" : "=r"(CurrentEl));
        if (((CurrentEl >> 2) & 3ULL) != 1ULL) {
            while (1) CPU_DISABLE_INTERRUPTS_AND_HALT();
        }

        UINT64 Ttbr0Phys = AllocPageTable();
        UINT64 Ttbr1Phys = AllocPageTable();
        UINT64 *L0Low  = (UINT64*)Ttbr0Phys;
        UINT64 *L0Hhdm = (UINT64*)Ttbr1Phys;

        // Pass 1: map all non-MMIO EFI descriptors as Normal WB (Identity + HHDM).
        for (UINT64 i = 0; i < EntryCount; i++) {
            EFI_MEMORY_DESCRIPTOR* EfiDesc = (EFI_MEMORY_DESCRIPTOR*)((UINT8*)EfiMap + (i * DescriptorSize));
            if (EfiDesc->Type == EFI_MEMORY_MMIO || EfiDesc->Type == EFI_MEMORY_MMIO_PORT) continue;
            UINT64 end = EfiDesc->PhysicalStart + EfiDesc->NumberOfPages * 4096ULL;
            if ((UniversalMap[i].Type == MEM_ACPI_RECLAIM || UniversalMap[i].Type == MEM_BOOTLOADER ||
                 UniversalMap[i].Type == MEM_USABLE) && dtb >= 4096 &&
                dtb >= EfiDesc->PhysicalStart && dtb < ~HHDM_OFFSET &&
                end >= dtb && end - dtb >= 40) {
                const UINT8* p = (const UINT8*)dtb;
                UINT32 n = ((UINT32)p[4]<<24) | ((UINT32)p[5]<<16) | (p[6]<<8) | p[7];
                if (p[0] == 0xd0 && p[1] == 0x0d && p[2] == 0xfe && p[3] == 0xed &&
                    n >= 40 && n <= 16U*1024*1024 && n <= end - dtb &&
                    n <= ~HHDM_OFFSET - dtb) boot_info->DtbAddress = dtb;
            }
            MapRange2MB_AA64(L0Low, L0Hhdm, EfiDesc->PhysicalStart,
                             EfiDesc->NumberOfPages * 0x1000ULL, AA64_ATTR_NORMAL_WB, 0);
        }

        // Explicitly ensure bootstrap buffers and kernel backing store are mapped as Normal WB.
        MapRange2MB_AA64(L0Low, L0Hhdm, KernelPhysBase, KernelPages * 0x1000ULL, AA64_ATTR_NORMAL_WB, 0);
        MapRange2MB_AA64(L0Low, L0Hhdm, gPageTablePoolBase, PAGE_TABLE_POOL_PAGES * 0x1000ULL, AA64_ATTR_NORMAL_WB, 0);
        MapRange2MB_AA64(L0Low, L0Hhdm, KernelStackBase, KERNEL_STACK_PAGES * 0x1000ULL, AA64_ATTR_NORMAL_WB, 0);
        MapRange2MB_AA64(L0Low, L0Hhdm, (UINT64)boot_info, sizeof(BootInfo), AA64_ATTR_NORMAL_WB, 0);
        MapRange2MB_AA64(L0Low, L0Hhdm, (UINT64)UniversalMap, EntryCount * sizeof(MemoryDescriptor), AA64_ATTR_NORMAL_WB, 0);
        if (boot_info->RsdpAddress) {
            MapRange2MB_AA64(L0Low, L0Hhdm, boot_info->RsdpAddress, 0x1000ULL, AA64_ATTR_NORMAL_WB, 0);
        }

        // Pass 2: map MMIO descriptors as Device-nGnRnE (non-executable) where not already mapped.
        for (UINT64 i = 0; i < EntryCount; i++) {
            EFI_MEMORY_DESCRIPTOR* EfiDesc = (EFI_MEMORY_DESCRIPTOR*)((UINT8*)EfiMap + (i * DescriptorSize));
            if (EfiDesc->Type != EFI_MEMORY_MMIO && EfiDesc->Type != EFI_MEMORY_MMIO_PORT) continue;
            MapRange2MB_AA64(L0Low, L0Hhdm, EfiDesc->PhysicalStart,
                             EfiDesc->NumberOfPages * 0x1000ULL, AA64_ATTR_DEVICE, 1);
        }

        // Pass 3: map GOP framebuffer as Normal NC where not already mapped as RAM.
        if (boot_info->Framebuffer.BaseAddress && boot_info->Framebuffer.BufferSize) {
            MapRange2MB_AA64(L0Low, L0Hhdm, boot_info->Framebuffer.BaseAddress,
                             boot_info->Framebuffer.BufferSize, AA64_ATTR_NORMAL_NC, 1);
        }

        // Map kernel virtual span at 4 KB granularity under TTBR1_EL1 (L0[511]).
        for (UINT64 Offset = 0; Offset < (KernelVirtEnd - KernelVirtBase); Offset += 0x1000ULL) {
            Map4KB_AA64(L0Hhdm, KernelVirtBase + Offset, KernelPhysBase + Offset);
        }

        // Flush newly written data structures and page tables to PoC before toggling MMU.
        CleanDataCacheToPoC((void*)gPageTablePoolBase, PAGE_TABLE_POOL_PAGES * 0x1000ULL);
        CleanDataCacheToPoC((void*)KernelPhysBase, KernelPages * 0x1000ULL);
        CleanDataCacheToPoC((void*)boot_info, sizeof(BootInfo));
        CleanDataCacheToPoC((void*)UniversalMap, EntryCount * sizeof(MemoryDescriptor));

        // Read supported physical address range from ID_AA64MMFR0_EL1.PARange (cap at 48-bit).
        UINT64 Mmfr0;
        __asm__ __volatile__("mrs %0, id_aa64mmfr0_el1" : "=r"(Mmfr0));
        UINT64 Ips = Mmfr0 & 0xFULL;
        if (Ips > 5ULL) Ips = 5ULL;

        // 48-bit VA, 4 KB granule (TG0 = 0b00, TG1 = 0b10), WB Inner Shareable walks.
        UINT64 Tcr = 16ULL
                   | (1ULL << 8)  | (1ULL << 10) | (3ULL << 12) | (0ULL << 14)
                   | (16ULL << 16)| (1ULL << 24) | (1ULL << 26) | (3ULL << 28) | (2ULL << 30)
                   | (Ips << 32);

        // Attr0 = Device-nGnRnE (0x00), Attr1 = Normal WB (0xFF), Attr2 = Normal NC (0x44).
        UINT64 Mair = 0x00ULL | (0xFFULL << 8) | (0x44ULL << 16);

        SwitchToHigherHalfAA64(Ttbr0Phys, Ttbr1Phys, Tcr, Mair, EntryPoint, BootInfoVirt, StackTopVirt);
    #endif

    // Failsafe halt loop (unreachable)
    while (1) {
        CPU_DISABLE_INTERRUPTS_AND_HALT();
    }

    return 0;
}
