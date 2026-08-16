// File: ./src/boot/arm64/stage2.c
// ==============================================================================
// Bare-Metal ARM64 Stage 2 Bootloader
// Target:      ARMv8-A (64-bit Execution State / EL1)
// Description: Reads FAT32 filesystem from memory-mapped storage, parses 64-bit
//              kernel ELF binary, relocates memory segments, initializes RAMFB
//              graphics, constructs BootInfo, and transfers control to kernel.
// ==============================================================================

#include <bootinfo.h>

// ==============================================================================
// 1. ARCHITECTURE-SPECIFIC MACROS & HARDWARE MAPPINGS
// ==============================================================================

// Executes ARM Wait For Interrupt (wfi) instruction to suspend CPU execution.
#define CPU_HALT() __asm__ __volatile__("wfi")

// Masks asynchronous exceptions in DAIF system register and halts execution.
#define CPU_DISABLE_INTERRUPTS_AND_HALT() __asm__ __volatile__("msr daifset, #2; wfi")

// Target file name string expected on FAT32 boot partition (8.3 padded format).
#define KERNEL_FILE_NAME "KRNL64  ELF"

// Target physical memory layout boundaries (QEMU 'virt' Platform)
#define STAGING_LOAD_ADDR       0x42000000ULL  // RAM staging buffer for file reads
#define DISK_IMAGE_BASE_ADDR    0x44000000ULL  // Base address for memory-mapped disk image
#define RAMFB_BASE_ADDR         0x4E000000ULL  // RAM allocation for Framebuffer VRAM

// Hardware MMIO Port Definitions (QEMU virt)
#define FW_CFG_DATA             ((volatile UINT8*) 0x09020000ULL) // QEMU FW_CFG Data Port
#define FW_CFG_SEL              ((volatile UINT16*)0x09020008ULL) // QEMU FW_CFG Selector Port
#define FW_CFG_DMA_ADDR_HIGH    ((volatile UINT32*)0x09020010ULL) // FW_CFG DMA Address High 32-bit
#define FW_CFG_DMA_ADDR_LOW     ((volatile UINT32*)0x09020014ULL) // FW_CFG DMA Address Low 32-bit

// QEMU Firmware Configuration Control Identifiers
#define FW_CFG_FILE_DIR         0x0019
#define FW_CFG_DMA_CTL_ERROR    0x01
#define FW_CFG_DMA_CTL_READ     0x02
#define FW_CFG_DMA_CTL_SKIP     0x04
#define FW_CFG_DMA_CTL_SELECT   0x08
#define FW_CFG_DMA_CTL_WRITE    0x10

#define DRM_FOURCC(a, b, c, d)  ((UINT32)(a) | ((UINT32)(b) << 8) | ((UINT32)(c) << 16) | ((UINT32)(d) << 24))


// ==============================================================================
// 2. DATA STRUCTURES
// ==============================================================================

// QEMU FW_CFG DMA Command Access Structure
typedef struct {
    UINT32 control;             // Big-endian DMA control/status flags
    UINT32 length;              // Big-endian transfer length in bytes
    UINT64 address;             // Big-endian physical memory destination address
} __attribute__((packed, aligned(16))) FWCfgDmaAccess;

// QEMU FW_CFG Directory Entry Structure
typedef struct {
    UINT32 size;                // Big-endian file size in bytes
    UINT16 select;              // Big-endian selector key identifier
    UINT16 reserved;            // Reserved alignment field
    char   name[56];            // Null-terminated file path string
} __attribute__((packed)) FWCfgFile;

// Standard FAT32 32-Byte Directory Entry Layout
typedef struct {
    char   name[11];            // 8.3 Short Filename format (padded with spaces)
    UINT8  attr;                // File attribute bits
    UINT8  nt_res;              // Reserved field
    UINT8  crt_time_tenth;      // Creation timestamp (tenths of a second)
    UINT16 crt_time;            // Creation time field
    UINT16 crt_date;            // Creation date field
    UINT16 lst_acc_date;        // Last access date
    UINT16 cluster_high;        // Upper 16 bits of starting cluster index
    UINT16 wrt_time;            // Last modification time
    UINT16 wrt_date;            // Last modification date
    UINT16 cluster_low;         // Lower 16 bits of starting cluster index
    UINT32 file_size;           // File size in bytes
} __attribute__((packed)) FAT32_DirEntry;

// Standard 64-bit ELF Executable File Header
typedef struct {
    UINT8  e_ident[16];         // ELF Identification bytes (\x7F "ELF")
    UINT16 e_type;              // Object file type identifier
    UINT16 e_machine;           // Target architecture machine type
    UINT32 e_version;           // Object file version
    UINT64 e_entry;             // Execution entry point virtual memory address
    UINT64 e_phoff;             // Program header table file offset
    UINT64 e_shoff;             // Section header table file offset
    UINT32 e_flags;             // Processor-specific execution flags
    UINT16 e_ehsize;            // ELF header size in bytes
    UINT16 e_phentsize;         // Size of single entry in Program Header table
    UINT16 e_phnum;             // Number of entries in Program Header table
} __attribute__((packed)) Elf64_Ehdr;

// Standard 64-bit ELF Program Header Descriptor
typedef struct {
    UINT32 p_type;              // Segment entry type (1 = PT_LOAD)
    UINT32 p_flags;             // Segment execution/access permission flags
    UINT64 p_offset;            // Segment file offset
    UINT64 p_vaddr;             // Virtual load address target
    UINT64 p_paddr;             // Physical load address target
    UINT64 p_filesz;            // Byte count of segment data stored in file image
    UINT64 p_memsz;             // Byte count required by segment in RAM memory space
    UINT64 p_align;             // Alignment memory boundary constraint
} __attribute__((packed)) Elf64_Phdr;

// QEMU RAMFB Configuration Transfer Control Block (28-Byte Payload)
typedef struct {
    UINT64 addr;                // Big-endian physical base address of Framebuffer VRAM
    UINT32 fourcc;              // Big-endian DRM FourCC pixel layout descriptor
    UINT32 flags;               // Display flags
    UINT32 width;               // Big-endian horizontal screen resolution
    UINT32 height;              // Big-endian vertical screen resolution
    UINT32 stride;              // Big-endian byte count per horizontal line (pitch)
} __attribute__((packed)) RAMFBCfg;


// ==============================================================================
// 3. GLOBAL STATE VARIABLES
// ==============================================================================

static BootInfo boot_info;
static MemoryDescriptor mem_map[1];

static volatile FWCfgDmaAccess dma_cmd __attribute__((aligned(16)));
static volatile RAMFBCfg ramfb_cfg __attribute__((aligned(16)));


// ==============================================================================
// 4. UTILITY & HELPER FUNCTIONS
// ==============================================================================

// Reads a 16-bit unaligned unsigned integer from memory (Little-Endian).
static inline UINT16 read_u16(const void* ptr) {
    const UINT8* b = (const UINT8*)ptr;
    return (UINT16)b[0] | ((UINT16)b[1] << 8);
}

// Reads a 32-bit unaligned unsigned integer from memory (Little-Endian).
static inline UINT32 read_u32(const void* ptr) {
    const UINT8* b = (const UINT8*)ptr;
    return (UINT32)b[0] | ((UINT32)b[1] << 8) | ((UINT32)b[2] << 16) | ((UINT32)b[3] << 24);
}

// Enables Advanced SIMD and Floating-Point execution via EL1 Coprocessor Access Register.
static void EnableFPSIMD(void) {
    UINT64 cpacr;
    __asm__ __volatile__("mrs %0, cpacr_el1" : "=r"(cpacr));
    cpacr |= (3ULL << 20); // Set FPEN bits (20:21) to grant full access at EL1
    __asm__ __volatile__("msr cpacr_el1, %0" :: "r"(cpacr));
    __asm__ __volatile__("isb"); // Flush instruction pipeline barrier
}

// Low-level memory copy helper (equivalent to standard memcpy).
static void* Boot_Memcpy(void* dest, const void* src, UINT64 n) {
    volatile UINT8* d = (volatile UINT8*)dest;
    volatile const UINT8* s = (volatile const UINT8*)src;
    while (n--) *d++ = *s++;
    return dest;
}

// Low-level memory initialization helper (equivalent to standard memset).
static void* Boot_Memset(void* dest, int c, UINT64 n) {
    volatile UINT8* d = (volatile UINT8*)dest;
    while (n--) *d++ = (UINT8)c;
    return dest;
}

// Compares two memory buffers (equivalent to standard memcmp).
static int Boot_Memcmp(const void* s1, const void* s2, UINT64 n) {
    const UINT8* p1 = (const UINT8*)s1;
    const UINT8* p2 = (const UINT8*)s2;
    while (n--) {
        if (*p1 != *p2) return *p1 - *p2;
        p1++; p2++;
    }
    return 0;
}

// Synchronizes Data Cache (D-Cache) and Instruction Cache (I-Cache) for ARM64.
static void FlushInstructionCache(void* address, UINT64 length) {
    UINT64 ctr_el0;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr_el0));

    UINT64 d_stride = 4 << ((ctr_el0 >> 16) & 0xF);
    UINT64 i_stride = 4 << (ctr_el0 & 0xF);

    UINT64 start = (UINT64)address;
    UINT64 end = start + length;

    // 1. Clean Data Cache line-by-line to Point of Unification (PoU)
    UINT64 addr = start & ~(d_stride - 1);
    for (; addr < end; addr += d_stride) {
        __asm__ __volatile__("dc cvau, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__("dsb ish" : : : "memory");

    // 2. Invalidate Instruction Cache line-by-line to Point of Unification (PoU)
    addr = start & ~(i_stride - 1);
    for (; addr < end; addr += i_stride) {
        __asm__ __volatile__("ic ivau, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__("dsb ish\n\tisb" : : : "memory");
}


// ==============================================================================
// 5. HARDWARE DRIVERS
// ==============================================================================

// Configures QEMU Linear RAMFB display device via FW_CFG DMA interface.
static void SetupRAMFB(UINT64 base_addr, UINT32 width, UINT32 height) {
    *FW_CFG_SEL = __builtin_bswap16(FW_CFG_FILE_DIR);

    UINT32 count = 0;
    for (int i = 0; i < 4; i++) {
        count = (count << 8) | *FW_CFG_DATA;
    }

    UINT16 ramfb_select = 0;

    // Scan FW_CFG directory entries for target "etc/ramfb" string
    for (UINT32 i = 0; i < count; i++) {
        FWCfgFile file;
        UINT8* fptr = (UINT8*)&file;
        for (UINT64 j = 0; j < sizeof(FWCfgFile); j++) {
            fptr[j] = *FW_CFG_DATA;
        }

        if (Boot_Memcmp(file.name, "etc/ramfb", 9) == 0) {
            ramfb_select = __builtin_bswap16(file.select);
            break;
        }
    }

    if (!ramfb_select) return;

    // Construct big-endian RAMFB configuration structure
    ramfb_cfg.addr   = __builtin_bswap64(base_addr);
    ramfb_cfg.fourcc = __builtin_bswap32(DRM_FOURCC('X', 'R', '2', '4')); // 32-bit BGRX layout
    ramfb_cfg.flags  = 0;
    ramfb_cfg.width  = __builtin_bswap32(width);
    ramfb_cfg.height = __builtin_bswap32(height);
    ramfb_cfg.stride = __builtin_bswap32(width * 4);

    // Build DMA access packet
    dma_cmd.address = __builtin_bswap64((UINT64)(unsigned long long)&ramfb_cfg);
    dma_cmd.length  = __builtin_bswap32(sizeof(RAMFBCfg));
    dma_cmd.control = __builtin_bswap32(((UINT32)ramfb_select << 16) | FW_CFG_DMA_CTL_WRITE | FW_CFG_DMA_CTL_SELECT);

    __asm__ __volatile__("dsb sy" ::: "memory");

    // Submit DMA address to hardware registers
    UINT64 dma_phys = (UINT64)(unsigned long long)&dma_cmd;
    *FW_CFG_DMA_ADDR_HIGH = __builtin_bswap32((UINT32)(dma_phys >> 32));
    *FW_CFG_DMA_ADDR_LOW  = __builtin_bswap32((UINT32)(dma_phys & 0xFFFFFFFF));

    // Poll DMA status until completion
    while (__builtin_bswap32(dma_cmd.control) & ~0x01ULL) {
        __asm__ __volatile__("yield");
    }

    __asm__ __volatile__("dsb sy" ::: "memory");
}

// Reads raw LBA disk sectors from memory-mapped block storage device into RAM.
static void Disk_ReadSectors(UINT32 lba, UINT32 count, void* buffer) {
    UINT8* raw_disk = (UINT8*)DISK_IMAGE_BASE_ADDR;
    Boot_Memcpy(buffer, raw_disk + (lba * 512), count * 512);
}


// ==============================================================================
// 6. MAIN BOOTLOADER ENTRY POINT
// ==============================================================================

void stage2_main(void) {
    
    // ==========================================================================
    // STEP 1: LOW-LEVEL CPU INITIALIZATION
    // ==========================================================================
    EnableFPSIMD();

    // ==========================================================================
    // STEP 2: FAT32 FILE SYSTEM INITIALIZATION & KERNEL LOADING
    // ==========================================================================
    static UINT8 sector_buf[512] __attribute__((aligned(16)));
    UINT32 partition_lba_offset = 0;

    // Read Master Boot Record (MBR / LBA 0) to evaluate partition table
    Disk_ReadSectors(0, 1, sector_buf);

    UINT16 bytes_per_sector = read_u16(&sector_buf[11]);

    // Handle standard partition table offset if sector 0 is MBR rather than VBR
    if (bytes_per_sector != 512) {
        partition_lba_offset = read_u32(&sector_buf[0x1C6]);
        Disk_ReadSectors(partition_lba_offset, 1, sector_buf);
    }

    // Extract Volume Boot Record (BPB) parameters
    UINT16 reserved_sectors    = read_u16(&sector_buf[14]);
    UINT8  fat_count           = sector_buf[16];
    UINT32 sectors_per_fat_32  = read_u32(&sector_buf[36]);
    UINT32 root_cluster        = read_u32(&sector_buf[44]);
    UINT8  sectors_per_cluster = sector_buf[13];

    // Calculate Data Region and Root Directory sector locations
    UINT32 data_start_lba = partition_lba_offset + reserved_sectors + (fat_count * sectors_per_fat_32);
    UINT32 root_dir_lba   = data_start_lba + ((root_cluster - 2) * sectors_per_cluster);

    // Read Root Directory entries into staging buffer
    Disk_ReadSectors(root_dir_lba, sectors_per_cluster, (void*)STAGING_LOAD_ADDR);
    FAT32_DirEntry* entry = (FAT32_DirEntry*)STAGING_LOAD_ADDR;

    UINT32 kernel_cluster = 0;

    // Scan Root Directory for target kernel binary
    for (int i = 0; i < 128; i++) {
        if (Boot_Memcmp(entry[i].name, KERNEL_FILE_NAME, 11) == 0) {
            kernel_cluster = ((UINT32)read_u16(&entry[i].cluster_high) << 16) | read_u16(&entry[i].cluster_low);
            break;
        }
    }

    if (!kernel_cluster) {
        while (1) CPU_HALT();
    }

    // Load file clusters into temporary staging memory
    UINT32 kernel_lba = data_start_lba + ((kernel_cluster - 2) * sectors_per_cluster);
    Disk_ReadSectors(kernel_lba, 2048, (void*)STAGING_LOAD_ADDR);

    // ==========================================================================
    // STEP 3: PARSE ELF64 & RELOCATE PROGRAM SEGMENTS
    // ==========================================================================
    Elf64_Ehdr* elf_hdr = (Elf64_Ehdr*)STAGING_LOAD_ADDR;

    // Validate ELF Magic Identifier sequence
    if (Boot_Memcmp(elf_hdr->e_ident, "\x7f" "ELF", 4) != 0) {
        while (1) CPU_HALT();
    }

    Elf64_Phdr* phdr = (Elf64_Phdr*)(STAGING_LOAD_ADDR + elf_hdr->e_phoff);

    for (int i = 0; i < elf_hdr->e_phnum; i++) {
        // Process loadable program segments exclusively (PT_LOAD)
        if (phdr[i].p_type == 1) {
            UINT64 dest = phdr[i].p_paddr ? phdr[i].p_paddr : phdr[i].p_vaddr;

            // Translate higher-half virtual addresses to physical RAM addresses
            if (dest >= 0xFFFFFFFF80000000ULL) dest -= 0xFFFFFFFF80000000ULL;
            else if (dest >= 0xFFFF800000000000ULL) dest -= 0xFFFF800000000000ULL;

            // Copy segment payload from staging buffer to target memory address
            Boot_Memcpy((void*)dest, (void*)(STAGING_LOAD_ADDR + phdr[i].p_offset), phdr[i].p_filesz);

            // Zero-initialize remaining uninitialized section space (.bss)
            if (phdr[i].p_memsz > phdr[i].p_filesz) {
                Boot_Memset((void*)(dest + phdr[i].p_filesz), 0, phdr[i].p_memsz - phdr[i].p_filesz);
            }

            // Flush Data Cache and invalidate Instruction Cache for loaded code
            FlushInstructionCache((void*)dest, phdr[i].p_memsz);
        }
    }

    // ==========================================================================
    // STEP 4: HARDWARE SETUP & UNIVERSAL BOOTINFO POPULATION
    // ==========================================================================
    // Initialize RAMFB display device
    SetupRAMFB(RAMFB_BASE_ADDR, 1024, 768);

    // Populate universal BootInfo metadata structure
    boot_info.Version                  = 1;
    boot_info.Framebuffer.BaseAddress  = RAMFB_BASE_ADDR;
    boot_info.Framebuffer.BufferSize   = 1024 * 768 * 4;
    boot_info.Framebuffer.Width        = 1024;
    boot_info.Framebuffer.Height       = 768;
    boot_info.Framebuffer.Pitch        = 1024 * 4;
    boot_info.Framebuffer.Bpp          = 32;

    // Construct identity physical memory descriptor
    mem_map[0].PhysicalStart = 0x40000000;
    mem_map[0].NumberOfPages = 262144; // Total 1GB RAM space (4KB pages)
    mem_map[0].Type          = MEM_USABLE;

    boot_info.MemoryMap.DescriptorsAddress = (UINT64)(unsigned long long)mem_map;
    boot_info.MemoryMap.DescriptorCount    = 1;

    // ==========================================================================
    // STEP 5: KERNEL HANDOFF
    // ==========================================================================
    // Cast ELF entry point address to function pointer matching AAPCS64 convention
    typedef void (*KernelEntryPoint)(BootInfo*);
    KernelEntryPoint _start = (KernelEntryPoint)elf_hdr->e_entry;

    // Execute kernel entry point passing BootInfo address in register X0
    _start(&boot_info);

    // Failsafe execution halt in case the kernel main loop unexpectedly returns
    while (1) {
        CPU_DISABLE_INTERRUPTS_AND_HALT();
    }
}