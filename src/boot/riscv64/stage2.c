// File: ./src/boot/riscv64/stage2.c
// ==============================================================================
// Bare-Metal RISC-V 64 Stage 2 Bootloader
// Target:      RISC-V 64-bit (RV64GC / QEMU 'virt' Platform)
// Description: Parses DTB/FDT memory layout, traverses FAT32 cluster chains from
//              memory-mapped storage, loads higher-half ELF64 kernel, initializes
//              RAMFB graphics, builds Sv39 Identity + HHDM + Higher-Half page
//              tables, transitions from M-mode to S-mode, and jumps to kernel.
// ==============================================================================

#include <bootinfo.h>
#include <elf.h>

// ==============================================================================
// 1. ARCHITECTURE-SPECIFIC MACROS & HARDWARE MAPPINGS
// ==============================================================================

// Executes RISC-V Wait For Interrupt (wfi) instruction to suspend CPU execution.
#define CPU_HALT() __asm__ __volatile__("wfi")

// Clears MIE bit in mstatus (disables M-mode interrupts) and halts execution.
#define CPU_DISABLE_INTERRUPTS_AND_HALT() __asm__ __volatile__("csrci mstatus, 8; wfi")

// Target file name string expected on FAT32 boot partition (8.3 padded format).
#define KERNEL_FILE_NAME        "KRNL64  ELF"

// Higher-half virtual memory layout (Sv39 canonical addresses)
#define HHDM_OFFSET             0xFFFFFFC000000000ULL        // VPN[2] = 256..509 (direct map)
#define KERNEL_HH_BASE          0xFFFFFFFF80000000ULL        // VPN[2] = 510..511 (kernel space)
#define KERNEL_HH_LIMIT         0xFFFFFFFFFFFFF000ULL

// Target physical memory layout boundaries (QEMU RISC-V 'virt' Platform)
#define RAM_BASE_ADDR           0x80000000ULL                // Physical base address of RAM
#define RAM_DEFAULT_SIZE        0x40000000ULL                // Conservative 1GB fallback if DTB is absent
#define MMIO_LOW_BASE           0x00000000ULL                // Low MMIO window (CLINT, PLIC, UART, FW_CFG, PCI)
#define MMIO_LOW_SIZE           0x80000000ULL                // 2GB MMIO region below RAM_BASE_ADDR
#define STAGING_LOAD_ADDR       0x82000000ULL                // RAM staging buffer for file reads
#define DISK_IMAGE_BASE_ADDR    0x84000000ULL                // Base address for memory-mapped disk image
#define DISK_IMAGE_SIZE         (64ULL * 1024ULL * 1024ULL)  // 64MB disk image size (matches Makefile)
#define RAMFB_BASE_ADDR         0x8E000000ULL                // RAM allocation for Framebuffer VRAM
#define RAMFB_WIDTH             1024U                        // Default horizontal display resolution
#define RAMFB_HEIGHT            768U                         // Default vertical display resolution
#define RAMFB_SIZE              ((UINT64)RAMFB_WIDTH * RAMFB_HEIGHT * 4ULL)

// Dynamic bootstrap allocations carved from usable RAM (keeps .bss well below 0x80200000)
#define PT_POOL_PAGES           128ULL                       // 512 KB page table bump allocator
#define PT_POOL_SIZE            (PT_POOL_PAGES * 0x1000ULL)
#define KERNEL_STACK_PAGES      16ULL                        // 64 KB initial higher-half kernel stack
#define KERNEL_STACK_SIZE       (KERNEL_STACK_PAGES * 0x1000ULL)

// Table capacities
#define MAX_MEM_REGIONS         64                           // Maximum MemoryDescriptor entries emitted
#define MAX_RSV_REGIONS         32                           // Maximum FDT memreserve / reserved-memory entries
#define MAX_KERNEL_SEGS         16                           // Maximum PT_LOAD segments tracked for 4KB map
#define MAX_DIR_CLUSTERS        1024U                        // Safety cap against cyclic FAT32 root chains

// Hardware MMIO Port Definitions (QEMU virt RISC-V)
#define FW_CFG_DATA             ((volatile UINT8*) 0x10100000ULL) // QEMU FW_CFG Data Port
#define FW_CFG_SEL              ((volatile UINT16*)0x10100008ULL) // QEMU FW_CFG Selector Port
#define FW_CFG_DMA_ADDR_HIGH    ((volatile UINT32*)0x10100010ULL) // FW_CFG DMA Address High 32-bit
#define FW_CFG_DMA_ADDR_LOW     ((volatile UINT32*)0x10100014ULL) // FW_CFG DMA Address Low 32-bit

// QEMU Firmware Configuration Control Identifiers
#define FW_CFG_FILE_DIR         0x0019
#define FW_CFG_DMA_CTL_ERROR    0x01
#define FW_CFG_DMA_CTL_READ     0x02
#define FW_CFG_DMA_CTL_SKIP     0x04
#define FW_CFG_DMA_CTL_SELECT   0x08
#define FW_CFG_DMA_CTL_WRITE    0x10

#define DRM_FOURCC(a, b, c, d)  ((UINT32)(a) | ((UINT32)(b) << 8) | ((UINT32)(c) << 16) | ((UINT32)(d) << 24))

// Devicetree (FDT) Binary Constants
#define FDT_MAGIC               0xD00DFEEDU
#define FDT_MAX_SIZE            (16ULL * 1024ULL * 1024ULL)  // 16MB sanity cap on DTB total size
#define FDT_BEGIN_NODE          0x00000001U
#define FDT_END_NODE            0x00000002U
#define FDT_PROP                0x00000003U
#define FDT_NOP                 0x00000004U
#define FDT_END                 0x00000009U

// RISC-V Sv39 Page Table Entry Bits & SATP Mode
#define RV64_PTE_V              (1ULL << 0)                  // Valid
#define RV64_PTE_R              (1ULL << 1)                  // Readable
#define RV64_PTE_W              (1ULL << 2)                  // Writable
#define RV64_PTE_X              (1ULL << 3)                  // Executable
#define RV64_PTE_A              (1ULL << 6)                  // Accessed (pre-set for compatibility)
#define RV64_PTE_D              (1ULL << 7)                  // Dirty (pre-set for compatibility)
#define RV64_PPN_MASK           0x003FFFFFFFFFFC00ULL        // Bits [53:10] (44-bit PPN)
#define RV64_SATP_MODE_SV39     (8ULL << 60)                 // satp.MODE = 8 (Sv39)

// End of bootloader image symbol provided by src/boot/riscv64/linker.ld
extern char _end[];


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

// QEMU RAMFB Configuration Transfer Control Block (28-Byte Payload)
typedef struct {
    UINT64 addr;                // Big-endian physical base address of Framebuffer VRAM
    UINT32 fourcc;              // Big-endian DRM FourCC pixel layout descriptor
    UINT32 flags;               // Display flags
    UINT32 width;               // Big-endian horizontal screen resolution
    UINT32 height;              // Big-endian vertical screen resolution
    UINT32 stride;              // Big-endian byte count per horizontal line (pitch)
} __attribute__((packed)) RAMFBCfg;

// Internal FDT Reserved Physical Range Tracker
typedef struct {
    UINT64 start;
    UINT64 end;
} ReservedRange;

// Internal ELF64 PT_LOAD Mapping Descriptor
typedef struct {
    UINT64 vaddr;
    UINT64 paddr;
    UINT64 memsz;
} KernelSegment;


// ==============================================================================
// 3. GLOBAL STATE VARIABLES
// ==============================================================================

static BootInfo boot_info;
static MemoryDescriptor mem_map[MAX_MEM_REGIONS];
static UINT64 mem_map_count = 0;

static ReservedRange rsv_regions[MAX_RSV_REGIONS];
static UINT64 rsv_count = 0;

static KernelSegment kernel_segs[MAX_KERNEL_SEGS];
static UINT64 kernel_seg_count = 0;

static UINT64 g_pt_pool_base = 0;
static UINT64 g_pt_pool_used = 0;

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

// Reads a 32-bit big-endian integer byte-by-byte (alignment-safe).
static inline UINT32 read_be32(const UINT8* b) {
    return ((UINT32)b[0] << 24) | ((UINT32)b[1] << 16) | ((UINT32)b[2] << 8) | (UINT32)b[3];
}

// Reads a 64-bit big-endian integer byte-by-byte (alignment-safe).
static inline UINT64 read_be64(const UINT8* b) {
    return ((UINT64)read_be32(b) << 32) | (UINT64)read_be32(b + 4);
}

// Enables F/D Floating-Point extension instructions via mstatus register (FS bits 13:14 = 11).
static void EnableFPSIMD(void) {
    __asm__ __volatile__("csrs mstatus, %0" :: "r"(0x6000));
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

// Bounds-safe equality check for null-terminated FDT strings.
static int Boot_FdtStrEq(const UINT8* s, const UINT8* end, const char* target) {
    while (s < end && *target != '\0') {
        if (*s != (UINT8)*target) return 0;
        s++;
        target++;
    }
    return (s < end && *s == 0 && *target == '\0');
}

// Bounds-safe prefix check for FDT node names (e.g. "memory@").
static int Boot_FdtStrStartsWith(const UINT8* s, const UINT8* end, const char* prefix) {
    while (s < end && *prefix != '\0') {
        if (*s != (UINT8)*prefix) return 0;
        s++;
        prefix++;
    }
    return (*prefix == '\0');
}

// Synchronizes instruction and data pipelines on RISC-V using fence.i instruction.
static void FlushInstructionCache(void* address, UINT64 length) {
    (void)address;
    (void)length;
    __asm__ __volatile__("fence.i" ::: "memory");
}


// ==============================================================================
// 5. MEMORY MAP BUILDER & DEVICETREE (DTB / FDT) PARSER
// ==============================================================================

static __attribute__((noreturn)) void MemoryMapFailure(void) {
    const char* msg = "[FAIL] Stage 2 memory map capacity exhausted\r\n";
    volatile UINT8* uart = (volatile UINT8*)0x10000000ULL; // NS16550
    for (; *msg; msg++) {
        UINT32 budget = 100000U;
        while (!(uart[5] & 0x20U) && --budget) {}
        if (!budget) break;
        uart[0] = (UINT8)*msg;
    }
    while (1) CPU_DISABLE_INTERRUPTS_AND_HALT();
}

// Appends a usable RAM region (inward 4KB-aligned so partial pages are never claimed).
static void AddRawUsableRange(UINT64 start, UINT64 end) {
    if (end <= start || start > ~0xFFFULL) return;
    if (mem_map_count >= MAX_MEM_REGIONS) MemoryMapFailure();

    UINT64 aligned_start = (start + 0xFFFULL) & ~0xFFFULL;
    UINT64 aligned_end   = end & ~0xFFFULL;
    if (aligned_end <= aligned_start) return;

    mem_map[mem_map_count].PhysicalStart = aligned_start;
    mem_map[mem_map_count].NumberOfPages = (aligned_end - aligned_start) / 0x1000ULL;
    mem_map[mem_map_count].Type          = MEM_USABLE;
    mem_map[mem_map_count].Reserved      = 0;
    mem_map_count++;
}

// Records a reserved range extracted from FDT mem_rsvmap or /reserved-memory.
static void AddReservedRange(UINT64 start, UINT64 size) {
    if (size == 0) return;
    if (rsv_count >= MAX_RSV_REGIONS) MemoryMapFailure();
    UINT64 end = (size > (~0ULL - start)) ? ~0ULL : (start + size);
    rsv_regions[rsv_count].start = start;
    rsv_regions[rsv_count].end   = end;
    rsv_count++;
}

// Splits any overlapping MEM_USABLE descriptors and tags [start, end) with new_type.
static int MarkRegion(UINT64 start, UINT64 end, UINT32 new_type) {
    if (end <= start) return 1;

    UINT64 aligned_start = start & ~0xFFFULL;
    UINT64 aligned_end   = (end > ~0xFFFULL) ? ~0xFFFULL : ((end + 0xFFFULL) & ~0xFFFULL);
    if (aligned_end <= aligned_start) return 1;

    UINT64 orig_count = mem_map_count;
    for (UINT64 i = 0; i < orig_count; i++) {
        if (mem_map[i].Type != MEM_USABLE) continue;

        UINT64 r_start = mem_map[i].PhysicalStart;
        UINT64 r_end   = r_start + (mem_map[i].NumberOfPages * 0x1000ULL);
        if (aligned_end <= r_start || aligned_start >= r_end) continue;

        UINT64 ov_start = (aligned_start > r_start) ? aligned_start : r_start;
        UINT64 ov_end   = (aligned_end < r_end) ? aligned_end : r_end;

        if (ov_start == r_start && ov_end == r_end) {
            mem_map[i].Type = new_type;
        } else if (ov_start == r_start) {
            if (mem_map_count >= MAX_MEM_REGIONS) return 0;
            mem_map[i].PhysicalStart = ov_end;
            mem_map[i].NumberOfPages = (r_end - ov_end) / 0x1000ULL;
            mem_map[mem_map_count].PhysicalStart = ov_start;
            mem_map[mem_map_count].NumberOfPages = (ov_end - ov_start) / 0x1000ULL;
            mem_map[mem_map_count].Type          = new_type;
            mem_map[mem_map_count].Reserved      = 0;
            mem_map_count++;
        } else if (ov_end == r_end) {
            if (mem_map_count >= MAX_MEM_REGIONS) return 0;
            mem_map[i].NumberOfPages = (ov_start - r_start) / 0x1000ULL;
            mem_map[mem_map_count].PhysicalStart = ov_start;
            mem_map[mem_map_count].NumberOfPages = (ov_end - ov_start) / 0x1000ULL;
            mem_map[mem_map_count].Type          = new_type;
            mem_map[mem_map_count].Reserved      = 0;
            mem_map_count++;
        } else {
            if (mem_map_count + 1 >= MAX_MEM_REGIONS) return 0;
            mem_map[i].NumberOfPages = (ov_start - r_start) / 0x1000ULL;

            mem_map[mem_map_count].PhysicalStart = ov_start;
            mem_map[mem_map_count].NumberOfPages = (ov_end - ov_start) / 0x1000ULL;
            mem_map[mem_map_count].Type          = new_type;
            mem_map[mem_map_count].Reserved      = 0;
            mem_map_count++;

            mem_map[mem_map_count].PhysicalStart = ov_end;
            mem_map[mem_map_count].NumberOfPages = (r_end - ov_end) / 0x1000ULL;
            mem_map[mem_map_count].Type          = MEM_USABLE;
            mem_map[mem_map_count].Reserved      = 0;
            mem_map_count++;
        }
    }
    return 1;
}

// A failed split may leave a partially updated map. Never publish or reuse it.
static void ReserveRegion(UINT64 start, UINT64 end, UINT32 type) {
    if (!MarkRegion(start, end, type)) MemoryMapFailure();
}

// Finds the first 4KB-aligned usable RAM region of size bytes and marks it MEM_BOOTLOADER.
static UINT64 AllocUsableBlock(UINT64 size) {
    if (!size || size > ~0xFFFULL) MemoryMapFailure();
    UINT64 aligned_size = (size + 0xFFFULL) & ~0xFFFULL;
    for (UINT64 i = 0; i < mem_map_count; i++) {
        if (mem_map[i].Type != MEM_USABLE) continue;
        UINT64 avail = mem_map[i].NumberOfPages * 0x1000ULL;
        if (avail >= aligned_size) {
            UINT64 base = mem_map[i].PhysicalStart;
            ReserveRegion(base, base + aligned_size, MEM_BOOTLOADER);
            return base;
        }
    }
    while (1) CPU_DISABLE_INTERRUPTS_AND_HALT();
}

// Sorts mem_map ascending by PhysicalStart and merges adjacent regions of the same type.
static void SortAndCoalesceMemoryMap(void) {
    for (UINT64 i = 1; i < mem_map_count; i++) {
        MemoryDescriptor key = mem_map[i];
        UINT64 j = i;
        while (j > 0 && mem_map[j - 1].PhysicalStart > key.PhysicalStart) {
            mem_map[j] = mem_map[j - 1];
            j--;
        }
        mem_map[j] = key;
    }

    if (mem_map_count <= 1) return;

    UINT64 out = 0;
    for (UINT64 i = 1; i < mem_map_count; i++) {
        UINT64 prev_end = mem_map[out].PhysicalStart + (mem_map[out].NumberOfPages * 0x1000ULL);
        if (mem_map[out].Type == mem_map[i].Type && prev_end == mem_map[i].PhysicalStart) {
            mem_map[out].NumberOfPages += mem_map[i].NumberOfPages;
        } else {
            out++;
            mem_map[out] = mem_map[i];
        }
    }
    mem_map_count = out + 1;
}

// Decodes a 1-cell or 2-cell big-endian FDT address/size value.
static UINT64 ReadFdtCells(const UINT8* p, UINT32 cells) {
    if (cells == 1) return (UINT64)read_be32(p);
    if (cells == 2) return read_be64(p);
    return 0;
}

// Parses FDT header, mem_rsvmap, /memory nodes, and /reserved-memory children.
// Returns 1 if the DTB header is valid (and populates *out_dtb_size), 0 otherwise.
static int ParseDTB(UINT64 dtb_addr, UINT64* out_dtb_size) {
    *out_dtb_size = 0;
    if (!dtb_addr) return 0;

    const UINT8* fdt = (const UINT8*)dtb_addr;
    UINT32 magic = read_be32(fdt + 0);
    if (magic != FDT_MAGIC) return 0;

    UINT32 totalsize       = read_be32(fdt + 4);
    UINT32 off_dt_struct   = read_be32(fdt + 8);
    UINT32 off_dt_strings  = read_be32(fdt + 12);
    UINT32 off_mem_rsvmap  = read_be32(fdt + 16);
    UINT32 size_dt_strings = read_be32(fdt + 32);
    UINT32 size_dt_struct  = read_be32(fdt + 36);

    if (totalsize < 40 || (UINT64)totalsize > FDT_MAX_SIZE) return 0;
    if (off_mem_rsvmap > totalsize ||
        off_dt_struct > totalsize || size_dt_struct > (totalsize - off_dt_struct) ||
        off_dt_strings > totalsize || size_dt_strings > (totalsize - off_dt_strings)) {
        return 0;
    }

    *out_dtb_size = (UINT64)totalsize;

    // 1. Parse Memory Reservation Block (/memreserve/)
    UINT64 rsv_off = (UINT64)off_mem_rsvmap;
    while (rsv_off <= (UINT64)totalsize - 16ULL) {
        UINT64 addr = read_be64(fdt + rsv_off);
        UINT64 size = read_be64(fdt + rsv_off + 8);
        if (addr == 0 && size == 0) break;
        AddReservedRange(addr, size);
        rsv_off += 16ULL;
    }

    // 2. Walk Structure Block Tokens
    const UINT8* struct_base = fdt + off_dt_struct;
    const UINT8* struct_end  = struct_base + size_dt_struct;
    const UINT8* strings     = fdt + off_dt_strings;
    const UINT8* strings_end = strings + size_dt_strings;
    const UINT8* p           = struct_base;

    UINT32 depth             = 0;
    UINT32 root_addr_cells   = 2; // Devicetree spec defaults
    UINT32 root_size_cells   = 1;
    UINT32 resmem_addr_cells = 2;
    UINT32 resmem_size_cells = 1;

    int in_resmem            = 0;
    int node_is_mem_name     = 0;
    int node_is_mem_type     = 0;
    const UINT8* mem_reg_ptr = 0;
    UINT32 mem_reg_len       = 0;

    while ((UINT64)(struct_end - p) >= 4ULL) {
        UINT32 token = read_be32(p);
        p += 4;

        if (token == FDT_BEGIN_NODE) {
            const UINT8* name = p;
            while (p < struct_end && *p != 0) p++;
            if (p >= struct_end) break;
            p++; // Skip trailing '\0'

            UINT64 rel = ((UINT64)(p - struct_base) + 3ULL) & ~3ULL;
            if (rel > (UINT64)size_dt_struct) break;
            p = struct_base + rel;

            depth++;
            if (depth == 2) {
                node_is_mem_name = Boot_FdtStrEq(name, struct_end, "memory") ||
                                   Boot_FdtStrStartsWith(name, struct_end, "memory@");
                node_is_mem_type = 0;
                mem_reg_ptr      = 0;
                mem_reg_len      = 0;

                in_resmem = Boot_FdtStrEq(name, struct_end, "reserved-memory");
                if (in_resmem) {
                    resmem_addr_cells = root_addr_cells;
                    resmem_size_cells = root_size_cells;
                }
            }
        } else if (token == FDT_END_NODE) {
            if (depth == 2) {
                if ((node_is_mem_name || node_is_mem_type) && mem_reg_ptr != 0 &&
                    root_addr_cells >= 1 && root_addr_cells <= 2 &&
                    root_size_cells >= 1 && root_size_cells <= 2) {
                    UINT32 stride = (root_addr_cells + root_size_cells) * 4U;
                    for (UINT32 off = 0; off + stride <= mem_reg_len; off += stride) {
                        UINT64 base = ReadFdtCells(mem_reg_ptr + off, root_addr_cells);
                        UINT64 size = ReadFdtCells(mem_reg_ptr + off + (root_addr_cells * 4U), root_size_cells);
                        if (size > 0) {
                            UINT64 end = (size > (~0ULL - base)) ? ~0ULL : (base + size);
                            AddRawUsableRange(base, end);
                        }
                    }
                }
                in_resmem        = 0;
                node_is_mem_name = 0;
                node_is_mem_type = 0;
                mem_reg_ptr      = 0;
                mem_reg_len      = 0;
            }
            if (depth > 0) depth--;
        } else if (token == FDT_PROP) {
            if ((UINT64)(struct_end - p) < 8ULL) break;
            UINT32 len     = read_be32(p);
            UINT32 nameoff = read_be32(p + 4);
            p += 8;

            UINT64 adv = ((UINT64)len + 3ULL) & ~3ULL;
            if (adv > (UINT64)(struct_end - p) || nameoff >= size_dt_strings) break;

            const UINT8* val       = p;
            const UINT8* prop_name = strings + nameoff;
            p += adv;

            if (depth == 1) {
                if (len == 4 && Boot_FdtStrEq(prop_name, strings_end, "#address-cells")) {
                    root_addr_cells = read_be32(val);
                } else if (len == 4 && Boot_FdtStrEq(prop_name, strings_end, "#size-cells")) {
                    root_size_cells = read_be32(val);
                }
            } else if (depth == 2) {
                if (in_resmem) {
                    if (len == 4 && Boot_FdtStrEq(prop_name, strings_end, "#address-cells")) {
                        resmem_addr_cells = read_be32(val);
                    } else if (len == 4 && Boot_FdtStrEq(prop_name, strings_end, "#size-cells")) {
                        resmem_size_cells = read_be32(val);
                    }
                } else {
                    if (Boot_FdtStrEq(prop_name, strings_end, "device_type")) {
                        if (len >= 7 && Boot_Memcmp(val, "memory", 7) == 0) {
                            node_is_mem_type = 1;
                        }
                    } else if (Boot_FdtStrEq(prop_name, strings_end, "reg")) {
                        mem_reg_ptr = val;
                        mem_reg_len = len;
                    }
                }
            } else if (depth == 3 && in_resmem) {
                if (Boot_FdtStrEq(prop_name, strings_end, "reg") &&
                    resmem_addr_cells >= 1 && resmem_addr_cells <= 2 &&
                    resmem_size_cells >= 1 && resmem_size_cells <= 2) {
                    UINT32 stride = (resmem_addr_cells + resmem_size_cells) * 4U;
                    for (UINT32 off = 0; off + stride <= len; off += stride) {
                        UINT64 base = ReadFdtCells(val + off, resmem_addr_cells);
                        UINT64 size = ReadFdtCells(val + off + (resmem_addr_cells * 4U), resmem_size_cells);
                        AddReservedRange(base, size);
                    }
                }
            }
        } else if (token == FDT_NOP) {
            continue;
        } else if (token == FDT_END) {
            break;
        } else {
            break; // Unknown token; abort structure walk safely
        }
    }

    return 1;
}


// ==============================================================================
// 6. HARDWARE DRIVERS & FAT32 HELPERS
// ==============================================================================

// Configures QEMU Linear RAMFB display device via FW_CFG DMA interface.
// Returns 1 on success, 0 if "etc/ramfb" is absent or the DMA write reports an error.
static int SetupRAMFB(UINT64 base_addr, UINT32 width, UINT32 height) {
    *FW_CFG_SEL = __builtin_bswap16(FW_CFG_FILE_DIR);

    UINT32 count = 0;
    for (int i = 0; i < 4; i++) {
        count = (count << 8) | *FW_CFG_DATA;
    }

    UINT16 ramfb_select = 0;

    // Scan FW_CFG directory entries for exact null-terminated "etc/ramfb" string
    for (UINT32 i = 0; i < count; i++) {
        FWCfgFile file;
        UINT8* fptr = (UINT8*)&file;
        for (UINT64 j = 0; j < sizeof(FWCfgFile); j++) {
            fptr[j] = *FW_CFG_DATA;
        }

        if (Boot_Memcmp(file.name, "etc/ramfb", 10) == 0) {
            ramfb_select = __builtin_bswap16(file.select);
            break;
        }
    }

    if (!ramfb_select) {
        return 0;
    }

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

    __asm__ __volatile__("fence rw, rw" ::: "memory");

    // Submit DMA address to hardware registers
    UINT64 dma_phys = (UINT64)(unsigned long long)&dma_cmd;
    *FW_CFG_DMA_ADDR_HIGH = __builtin_bswap32((UINT32)(dma_phys >> 32));
    *FW_CFG_DMA_ADDR_LOW  = __builtin_bswap32((UINT32)(dma_phys & 0xFFFFFFFF));

    // Poll DMA status until completion using pause hint
    while (__builtin_bswap32(dma_cmd.control) & ~0x01U) {
        __asm__ __volatile__(
            ".option push\n\t"
            ".option arch, +zihintpause\n\t"
            "pause\n\t"
            ".option pop"
        );
    }

    __asm__ __volatile__("fence rw, rw" ::: "memory");

    if (__builtin_bswap32(dma_cmd.control) & FW_CFG_DMA_CTL_ERROR) {
        return 0;
    }

    return 1;
}

// Reads raw LBA disk sectors from memory-mapped block storage device into RAM.
static void Disk_ReadSectors(UINT32 lba, UINT32 count, void* buffer) {
    UINT64 max_sectors = DISK_IMAGE_SIZE / 512ULL;
    if ((UINT64)lba >= max_sectors || (UINT64)count > (max_sectors - (UINT64)lba)) {
        while (1) CPU_HALT();
    }
    UINT8* raw_disk = (UINT8*)DISK_IMAGE_BASE_ADDR;
    Boot_Memcpy(buffer, raw_disk + ((UINT64)lba * 512ULL), (UINT64)count * 512ULL);
}

// Looks up the next cluster in the FAT32 table using a 1-sector cache.
// Returns 0 on invalid cluster, bad cluster, out-of-range index, or End-Of-Chain.
static UINT32 FAT32_NextCluster(UINT32 cluster, UINT32 fat_start_lba, UINT32 sectors_per_fat) {
    static UINT8 fat_buf[512] __attribute__((aligned(8)));
    static UINT32 cached_lba = 0xFFFFFFFFU;

    UINT64 fat_offset = (UINT64)cluster * 4ULL;
    UINT32 fat_sector = (UINT32)(fat_offset / 512ULL);
    UINT32 ent_offset = (UINT32)(fat_offset % 512ULL);

    if (fat_sector >= sectors_per_fat) return 0;

    UINT32 target_lba = fat_start_lba + fat_sector;
    if (cached_lba != target_lba) {
        Disk_ReadSectors(target_lba, 1, fat_buf);
        cached_lba = target_lba;
    }

    UINT32 next = read_u32(&fat_buf[ent_offset]) & 0x0FFFFFFFU;
    if (next < 2U || next >= 0x0FFFFFF7U) return 0;
    return next;
}


// ==============================================================================
// 7. RISC-V SV39 PAGING & M-MODE TO S-MODE HIGHER-HALF HANDOFF
// ==============================================================================

static inline UINT64 MakePTE(UINT64 phys, UINT64 flags) {
    return ((phys >> 12) << 10) | flags;
}

static inline UINT64 PteToPhys(UINT64 pte) {
    return ((pte & RV64_PPN_MASK) >> 10) << 12;
}

// Allocates a zero-initialized 4 KB page from the bootstrap page table pool.
static UINT64 AllocPageTable(void) {
    if (g_pt_pool_used >= PT_POOL_PAGES) {
        while (1) CPU_DISABLE_INTERRUPTS_AND_HALT();
    }
    UINT64 page = g_pt_pool_base + (g_pt_pool_used * 0x1000ULL);
    g_pt_pool_used++;
    Boot_Memset((void*)page, 0, 0x1000ULL);
    return page;
}

// Maps a 2 MB megapage into both Identity (VPN[2]=0..253) and HHDM (VPN[2]=256..509),
// sharing L1 tables between both halves and keeping VPN[2]=510..511 strictly for kernel.
static void Map2MB_RV64(UINT64* root, UINT64 phys, UINT64 flags) {
    UINT64 aligned_phys = phys & ~0x1FFFFFULL;
    if (aligned_phys >= (254ULL << 30)) return;

    UINT64 l2_idx = (aligned_phys >> 30) & 0x1FFULL;
    UINT64 l1_idx = (aligned_phys >> 21) & 0x1FFULL;

    UINT64* l1;
    if ((root[l2_idx] & RV64_PTE_V) == 0) {
        UINT64 l1_phys = AllocPageTable();
        UINT64 ptr_pte = MakePTE(l1_phys, RV64_PTE_V); // Non-leaf: R=W=X=A=D=0
        root[l2_idx]          = ptr_pte;               // Identity: 0 + phys
        root[256ULL + l2_idx] = ptr_pte;               // HHDM:     0xFFFFFFC000000000 + phys
    }
    l1 = (UINT64*)PteToPhys(root[l2_idx]);

    if ((l1[l1_idx] & RV64_PTE_V) == 0) {
        l1[l1_idx] = MakePTE(aligned_phys, flags | RV64_PTE_V | RV64_PTE_A | RV64_PTE_D);
    }
}

static void MapRange2MB_RV64(UINT64* root, UINT64 start, UINT64 size, UINT64 flags) {
    if (size == 0) return;
    UINT64 curr = start & ~0x1FFFFFULL;
    UINT64 end  = (size > (~0ULL - start)) ? ~0ULL : (start + size);

    while (curr < end) {
        Map2MB_RV64(root, curr, flags);
        if (curr > (~0ULL - 0x200000ULL)) break;
        curr += 0x200000ULL;
    }
}

// Maps a single 4 KB kernel page into Sv39 higher-half space (VPN[2] = 510..511).
static void Map4KB_RV64(UINT64* root, UINT64 virt, UINT64 phys) {
    UINT64 l2_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l0_idx = (virt >> 12) & 0x1FFULL;

    UINT64* table = root;
    UINT64 indices[2] = { l2_idx, l1_idx };
    for (int level = 0; level < 2; level++) {
        UINT64 idx = indices[level];
        if ((table[idx] & RV64_PTE_V) == 0) {
            UINT64 next_phys = AllocPageTable();
            table[idx] = MakePTE(next_phys, RV64_PTE_V);
        }
        table = (UINT64*)PteToPhys(table[idx]);
    }

    table[l0_idx] = MakePTE(phys, RV64_PTE_V | RV64_PTE_R | RV64_PTE_W | RV64_PTE_X |
                                  RV64_PTE_A | RV64_PTE_D);
}

// Configures PMP0, delegates traps, enables Sv39 via satp, and drops from M-mode to S-mode.
__attribute__((noinline, noreturn))
static void SwitchToHigherHalfRV64(UINT64 satp, UINT64 entry_point,
                                   UINT64 boot_info_virt, UINT64 stack_top_virt) {
    register UINT64 r_satp    __asm__("t0") = satp;
    register UINT64 r_entry   __asm__("t1") = entry_point;
    register UINT64 r_info    __asm__("t2") = boot_info_virt;
    register UINT64 r_stack   __asm__("t3") = stack_top_virt;
    register UINT64 r_pmpaddr __asm__("t4") = 0x003FFFFFFFFFFFFFULL;
    register UINT64 r_medeleg __asm__("t5") = 0xB1FFULL;

    __asm__ __volatile__(
        "csrw mie, zero\n\t"
        "csrw mip, zero\n\t"
        "csrw sie, zero\n\t"
        "csrw sip, zero\n\t"
        "csrw stvec, zero\n\t"
        "csrw sscratch, zero\n\t"
        // Grant S-mode full RWX access to all physical addresses via PMP0 (NAPOT)
        "csrw pmpaddr0, t4\n\t"
        "csrwi pmpcfg0, 0x1F\n\t"
        // Delegate standard exceptions and S-mode interrupts (SSIP, STIP, SEIP) to S-mode
        "csrw medeleg, t5\n\t"
        "li t6, 0x222\n\t"
        "csrw mideleg, t6\n\t"
        // Permit S-mode reads of cycle, time, and instret CSRs
        "csrwi mcounteren, 7\n\t"
        // Enable Sstc (menvcfg.STCE = bit 63) so S-mode can program stimecmp
        // directly and receive Supervisor Timer Interrupts (scause = IRQ | 5)
        // without needing an M-mode CLINT trap trampoline.
        "li t6, 1\n\t"
        "slli t6, t6, 63\n\t"
        "csrs 0x30A, t6\n\t"
        // mstatus: clear SIE/MIE/SPIE/MPIE/SPP/MPP/MPRV/SUM/MXR, set MPP=S (01) and FS=11
        "li t6, 0xE19AA\n\t"
        "csrc mstatus, t6\n\t"
        "li t6, 0x6800\n\t"
        "csrs mstatus, t6\n\t"
        // Load entry point and Sv39 root, flush TLB & I-cache, switch SP/a0, execute mret
        "csrw mepc, t1\n\t"
        "csrw satp, t0\n\t"
        "sfence.vma zero, zero\n\t"
        "fence.i\n\t"
        "mv sp, t3\n\t"             // 16-byte aligned higher-half kernel stack
        "mv a0, t2\n\t"             // 1st argument (BootInfo*) in a0
        "mv a1, zero\n\t"
        "mv ra, zero\n\t"
        "mret\n\t"
        :
        : "r"(r_satp), "r"(r_entry), "r"(r_info), "r"(r_stack),
          "r"(r_pmpaddr), "r"(r_medeleg)
        : "t6", "a0", "a1", "ra", "memory"
    );
    __builtin_unreachable();
}


// ==============================================================================
// 8. MAIN BOOTLOADER ENTRY POINT
// ==============================================================================

void stage2_main(UINT64 hart_id, UINT64 dtb_addr) {
    // Only boot hart 0 proceeds; park any secondary harts safely
    if (hart_id != 0) {
        while (1) CPU_DISABLE_INTERRUPTS_AND_HALT();
    }

    // ==========================================================================
    // STEP 1: LOW-LEVEL CPU INITIALIZATION & DTB PARSING
    // ==========================================================================
    EnableFPSIMD();

    // Parse DTB before touching staging RAM so a caller-supplied FDT cannot be clobbered
    UINT64 dtb_size  = 0;
    int    dtb_valid = ParseDTB(dtb_addr, &dtb_size);

    if (mem_map_count == 0) {
        AddRawUsableRange(RAM_BASE_ADDR, RAM_BASE_ADDR + RAM_DEFAULT_SIZE);
    }

    // ==========================================================================
    // STEP 2: FAT32 CLUSTER CHAIN TRAVERSAL & KERNEL LOADING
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
        bytes_per_sector = read_u16(&sector_buf[11]);
        if (bytes_per_sector != 512) {
            while (1) CPU_HALT();
        }
    }

    // Extract and validate Volume Boot Record (BPB) parameters
    UINT16 reserved_sectors    = read_u16(&sector_buf[14]);
    UINT8  fat_count           = sector_buf[16];
    UINT32 sectors_per_fat_32  = read_u32(&sector_buf[36]);
    UINT32 root_cluster        = read_u32(&sector_buf[44]) & 0x0FFFFFFFU;
    UINT8  sectors_per_cluster = sector_buf[13];

    if (sectors_per_cluster == 0 || (sectors_per_cluster & (sectors_per_cluster - 1)) != 0 ||
        sectors_per_cluster > 128 || fat_count == 0 || sectors_per_fat_32 == 0 || root_cluster < 2) {
        while (1) CPU_HALT();
    }

    UINT32 fat_start_lba  = partition_lba_offset + reserved_sectors;
    UINT32 data_start_lba = fat_start_lba + (fat_count * sectors_per_fat_32);
    UINT32 max_entries    = (UINT32)sectors_per_cluster * 16U;
    UINT32 cluster_bytes  = (UINT32)sectors_per_cluster * 512U;

    // Follow FAT32 root directory cluster chain to locate KRNL64.ELF
    UINT32 dir_cluster      = root_cluster;
    UINT32 kernel_cluster   = 0;
    UINT32 kernel_file_size = 0;

    for (UINT32 hop = 0; hop < MAX_DIR_CLUSTERS && dir_cluster >= 2; hop++) {
        if ((dir_cluster - 2U) > ((0xFFFFFFFFU - data_start_lba) / sectors_per_cluster)) {
            while (1) CPU_HALT();
        }
        UINT32 dir_lba = data_start_lba + ((dir_cluster - 2U) * sectors_per_cluster);
        Disk_ReadSectors(dir_lba, sectors_per_cluster, (void*)STAGING_LOAD_ADDR);

        FAT32_DirEntry* entry = (FAT32_DirEntry*)STAGING_LOAD_ADDR;
        int end_of_dir = 0;

        for (UINT32 i = 0; i < max_entries; i++) {
            UINT8 first = (UINT8)entry[i].name[0];
            if (first == 0x00) { end_of_dir = 1; break; }  // End of directory
            if (first == 0xE5) continue;                    // Deleted entry
            if (entry[i].attr == 0x0F) continue;            // Long File Name (LFN) entry
            if ((entry[i].attr & 0x18) != 0) continue;      // Skip volume labels and subdirectories

            if (Boot_Memcmp(entry[i].name, KERNEL_FILE_NAME, 11) == 0) {
                kernel_cluster = (((UINT32)read_u16(&entry[i].cluster_high) << 16) |
                                  read_u16(&entry[i].cluster_low)) & 0x0FFFFFFFU;
                kernel_file_size = read_u32(&entry[i].file_size);
                break;
            }
        }

        if (kernel_cluster != 0 || end_of_dir) break;
        dir_cluster = FAT32_NextCluster(dir_cluster, fat_start_lba, sectors_per_fat_32);
    }

    if (kernel_cluster < 2 || kernel_file_size == 0) {
        while (1) CPU_HALT();
    }

    // Ensure the raw ELF file fits inside the staging window before the disk image
    if ((UINT64)kernel_file_size > (DISK_IMAGE_BASE_ADDR - STAGING_LOAD_ADDR)) {
        while (1) CPU_HALT();
    }

    // Follow FAT32 cluster chain to stream the entire kernel ELF into staging RAM
    UINT32 curr_cluster = kernel_cluster;
    UINT32 remaining    = kernel_file_size;
    UINT8* stage_ptr    = (UINT8*)STAGING_LOAD_ADDR;

    while (remaining > 0) {
        if (curr_cluster < 2 ||
            (curr_cluster - 2U) > ((0xFFFFFFFFU - data_start_lba) / sectors_per_cluster)) {
            while (1) CPU_HALT();
        }

        UINT32 cluster_lba = data_start_lba + ((curr_cluster - 2U) * sectors_per_cluster);
        UINT32 to_read     = (remaining + 511U) / 512U;
        if (to_read > sectors_per_cluster) to_read = sectors_per_cluster;

        Disk_ReadSectors(cluster_lba, to_read, stage_ptr);

        if (remaining <= cluster_bytes) break;
        remaining -= cluster_bytes;
        stage_ptr += cluster_bytes;

        curr_cluster = FAT32_NextCluster(curr_cluster, fat_start_lba, sectors_per_fat_32);
    }

    // ==========================================================================
    // STEP 3: PARSE ELF64 & RELOCATE HIGHER-HALF PROGRAM SEGMENTS
    // ==========================================================================
    if (kernel_file_size < sizeof(Elf64_Ehdr)) {
        while (1) CPU_HALT();
    }

    Elf64_Ehdr* elf_hdr = (Elf64_Ehdr*)STAGING_LOAD_ADDR;

    // Validate ELF64 magic, class, endianness, version, type, and target architecture
    if (elf_hdr->e_ident[EI_MAG0] != ELFMAG0 || elf_hdr->e_ident[EI_MAG1] != ELFMAG1 ||
        elf_hdr->e_ident[EI_MAG2] != ELFMAG2 || elf_hdr->e_ident[EI_MAG3] != ELFMAG3 ||
        elf_hdr->e_ident[EI_CLASS] != ELFCLASS64 ||
        elf_hdr->e_ident[EI_DATA] != ELFDATA2LSB ||
        elf_hdr->e_ident[EI_VERSION] != EV_CURRENT ||
        elf_hdr->e_type != ET_EXEC ||
        elf_hdr->e_machine != EM_RISCV) {
        while (1) CPU_HALT();
    }

    if (elf_hdr->e_phnum == 0 || elf_hdr->e_phentsize < sizeof(Elf64_Phdr) ||
        elf_hdr->e_phoff > kernel_file_size ||
        ((UINT64)elf_hdr->e_phnum * elf_hdr->e_phentsize) > (kernel_file_size - elf_hdr->e_phoff)) {
        while (1) CPU_HALT();
    }

    UINT64 entry_point      = elf_hdr->e_entry;
    UINT64 kernel_virt_base = ~0ULL;
    UINT64 kernel_virt_end  = 0;
    UINT64 kernel_start     = ~0ULL;
    UINT64 kernel_end       = 0;

    for (UINT16 i = 0; i < elf_hdr->e_phnum; i++) {
        Elf64_Phdr* phdr = (Elf64_Phdr*)(
            STAGING_LOAD_ADDR + elf_hdr->e_phoff + ((UINT64)i * elf_hdr->e_phentsize));

        if (phdr->p_type != PT_LOAD || phdr->p_memsz == 0) continue;

        if (kernel_seg_count >= MAX_KERNEL_SEGS ||
            phdr->p_filesz > phdr->p_memsz ||
            phdr->p_offset > kernel_file_size ||
            phdr->p_filesz > (kernel_file_size - phdr->p_offset)) {
            while (1) CPU_HALT();
        }

        // Require higher-half virtual linking matching the universal boot protocol
        if (phdr->p_vaddr < KERNEL_HH_BASE ||
            phdr->p_memsz > (KERNEL_HH_LIMIT - phdr->p_vaddr)) {
            while (1) CPU_HALT();
        }

        UINT64 dest = phdr->p_paddr ? phdr->p_paddr : phdr->p_vaddr;

        // Translate higher-half virtual addresses to physical QEMU virt RAM (0x80000000 base)
        if (dest >= KERNEL_HH_BASE) {
            dest = (dest - KERNEL_HH_BASE) + RAM_BASE_ADDR;
        } else if (dest >= HHDM_OFFSET) {
            dest = (dest - HHDM_OFFSET) + RAM_BASE_ADDR;
        }

        // Ensure virtual and physical page offsets match for exact 4 KB mapping
        if ((phdr->p_vaddr & 0xFFFULL) != (dest & 0xFFFULL) ||
            phdr->p_memsz > (~0ULL - dest)) {
            while (1) CPU_HALT();
        }

        // Prevent overwriting the staging buffer while reading segments from it
        if (dest < DISK_IMAGE_BASE_ADDR && (dest + phdr->p_memsz) > STAGING_LOAD_ADDR) {
            while (1) CPU_HALT();
        }

        Boot_Memcpy((void*)dest, (void*)(STAGING_LOAD_ADDR + phdr->p_offset), phdr->p_filesz);

        if (phdr->p_memsz > phdr->p_filesz) {
            Boot_Memset((void*)(dest + phdr->p_filesz), 0, phdr->p_memsz - phdr->p_filesz);
        }

        FlushInstructionCache((void*)dest, phdr->p_memsz);

        kernel_segs[kernel_seg_count].vaddr = phdr->p_vaddr;
        kernel_segs[kernel_seg_count].paddr = dest;
        kernel_segs[kernel_seg_count].memsz = phdr->p_memsz;
        kernel_seg_count++;

        UINT64 v_start = phdr->p_vaddr & ~0xFFFULL;
        UINT64 v_end   = (phdr->p_vaddr + phdr->p_memsz + 0xFFFULL) & ~0xFFFULL;
        if (v_start < kernel_virt_base) kernel_virt_base = v_start;
        if (v_end > kernel_virt_end)    kernel_virt_end  = v_end;

        UINT64 p_start = dest & ~0xFFFULL;
        UINT64 p_end   = (dest + phdr->p_memsz + 0xFFFULL) & ~0xFFFULL;
        if (p_start < kernel_start) kernel_start = p_start;
        if (p_end > kernel_end)     kernel_end   = p_end;
    }

    if (kernel_seg_count == 0 || entry_point < kernel_virt_base || entry_point >= kernel_virt_end) {
        while (1) CPU_HALT();
    }

    // ==========================================================================
    // STEP 4: HARDWARE SETUP, FINAL MEMORY MAP & BOOTINFO POPULATION
    // ==========================================================================
    int ramfb_ready = SetupRAMFB(RAMFB_BASE_ADDR, RAMFB_WIDTH, RAMFB_HEIGHT);

    // Reserve bootloader, kernel, disk image, RAMFB, DTB, and FDT reserved ranges
    UINT64 bootloader_end = ((UINT64)(unsigned long long)_end + 0xFFFULL) & ~0xFFFULL;
    ReserveRegion(RAM_BASE_ADDR, bootloader_end, MEM_BOOTLOADER);
    ReserveRegion(kernel_start, kernel_end, MEM_KERNEL);
    ReserveRegion(DISK_IMAGE_BASE_ADDR, DISK_IMAGE_BASE_ADDR + DISK_IMAGE_SIZE, MEM_RESERVED);

    if (ramfb_ready) {
        ReserveRegion(RAMFB_BASE_ADDR, RAMFB_BASE_ADDR + RAMFB_SIZE, MEM_RESERVED);
    }
    if (dtb_valid && dtb_size > 0) {
        ReserveRegion(dtb_addr, dtb_addr + dtb_size, MEM_RESERVED);
    }
    for (UINT64 i = 0; i < rsv_count; i++) {
        ReserveRegion(rsv_regions[i].start, rsv_regions[i].end, MEM_RESERVED);
    }

    // Carve page table pool + higher-half kernel stack from free usable RAM
    UINT64 bootstrap_base = AllocUsableBlock(PT_POOL_SIZE + KERNEL_STACK_SIZE);
    g_pt_pool_base        = bootstrap_base;
    g_pt_pool_used        = 0;
    UINT64 stack_base     = bootstrap_base + PT_POOL_SIZE;
    Boot_Memset((void*)stack_base, 0, KERNEL_STACK_SIZE);

    SortAndCoalesceMemoryMap();

    Boot_Memset(&boot_info, 0, sizeof(BootInfo));
    boot_info.Version            = JOS_BOOT_VERSION;
    boot_info.Magic              = JOS_BOOT_MAGIC;
    boot_info.DtbAddress         = dtb_valid ? dtb_addr : 0;
    boot_info.HhdmOffset         = HHDM_OFFSET;
    boot_info.KernelPhysicalBase = kernel_start;

    if (ramfb_ready) {
        boot_info.Framebuffer.BaseAddress = RAMFB_BASE_ADDR;
        boot_info.Framebuffer.BufferSize  = RAMFB_SIZE;
        boot_info.Framebuffer.Width       = RAMFB_WIDTH;
        boot_info.Framebuffer.Height      = RAMFB_HEIGHT;
        boot_info.Framebuffer.Pitch       = RAMFB_WIDTH * 4;
        boot_info.Framebuffer.Bpp         = 32;
        boot_info.Framebuffer.Format      = FB_FORMAT_BGRX32;
        boot_info.Framebuffer.Reserved    = 0;
    }

    boot_info.MemoryMap.DescriptorsAddress = (UINT64)(unsigned long long)mem_map;
    boot_info.MemoryMap.DescriptorCount    = mem_map_count;

    // ==========================================================================
    // STEP 5: BUILD SV39 PAGE TABLES & DROP TO S-MODE AT HIGHER-HALF KERNEL
    // ==========================================================================
    UINT64 root_pt_phys = AllocPageTable();
    UINT64* root_pt     = (UINT64*)root_pt_phys;

    // 1. Map low MMIO (0x00000000 - 0x80000000: CLINT, PLIC, UART, FW_CFG, virtio, PCI) as RW
    MapRange2MB_RV64(root_pt, MMIO_LOW_BASE, MMIO_LOW_SIZE, RV64_PTE_R | RV64_PTE_W);

    // 2. Map RAMFB framebuffer as RW non-executable before general RAM mapping
    if (ramfb_ready) {
        MapRange2MB_RV64(root_pt, RAMFB_BASE_ADDR, RAMFB_SIZE, RV64_PTE_R | RV64_PTE_W);
    }

    // 3. Map all discovered RAM regions (plus explicit bootstrap/kernel backing) as RWX
    for (UINT64 i = 0; i < mem_map_count; i++) {
        MapRange2MB_RV64(root_pt, mem_map[i].PhysicalStart,
                         mem_map[i].NumberOfPages * 0x1000ULL,
                         RV64_PTE_R | RV64_PTE_W | RV64_PTE_X);
    }
    MapRange2MB_RV64(root_pt, RAM_BASE_ADDR, bootloader_end - RAM_BASE_ADDR,
                     RV64_PTE_R | RV64_PTE_W | RV64_PTE_X);
    MapRange2MB_RV64(root_pt, kernel_start, kernel_end - kernel_start,
                     RV64_PTE_R | RV64_PTE_W | RV64_PTE_X);
    MapRange2MB_RV64(root_pt, bootstrap_base, PT_POOL_SIZE + KERNEL_STACK_SIZE,
                     RV64_PTE_R | RV64_PTE_W | RV64_PTE_X);
    if (dtb_valid && dtb_size > 0) {
        MapRange2MB_RV64(root_pt, dtb_addr, dtb_size, RV64_PTE_R | RV64_PTE_W);
    }

    // 4. Map every higher-half PT_LOAD segment at 4 KB granularity (VPN[2] = 510..511)
    for (UINT64 i = 0; i < kernel_seg_count; i++) {
        UINT64 v_start = kernel_segs[i].vaddr & ~0xFFFULL;
        UINT64 v_end   = (kernel_segs[i].vaddr + kernel_segs[i].memsz + 0xFFFULL) & ~0xFFFULL;
        UINT64 p_start = kernel_segs[i].paddr & ~0xFFFULL;
        for (UINT64 off = 0; off < (v_end - v_start); off += 0x1000ULL) {
            Map4KB_RV64(root_pt, v_start + off, p_start + off);
        }
    }

    __asm__ __volatile__("fence rw, rw" ::: "memory");

    UINT64 satp           = RV64_SATP_MODE_SV39 | (root_pt_phys >> 12);
    UINT64 boot_info_virt = HHDM_OFFSET + (UINT64)(unsigned long long)&boot_info;
    UINT64 stack_top_virt = HHDM_OFFSET + stack_base + KERNEL_STACK_SIZE;

    SwitchToHigherHalfRV64(satp, entry_point, boot_info_virt, stack_top_virt);
}
