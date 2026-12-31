// File: ./src/kernel/exec/elf64.c
// ==============================================================================
// jOS Portable ELF64 Executable Loader Implementation
// Target:      Architecture-agnostic (x86_64, AArch64, RISC-V 64)
// Description: Parses and validates static ELF64 ET_EXEC images, enforces W^X
//              and user canonical bounds, merges segments that share a 4 KiB
//              boundary page cleanly, zeroes .bss, maps a guarded user stack,
//              and returns an isolated address space to the launch layer.
// ==============================================================================

#include <arch/capabilities.h>
#include <exec/elf64.h>
#include <arch/user_abi.h>
#include <syscall_abi.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <mm/kheap.h>
#include <lib/string.h>


// ==============================================================================
// 0. ELF64 ON-DISK STRUCTURES & CONSTANTS
// ==============================================================================

#define EI_CLASS      4U
#define EI_DATA       5U
#define EI_VERSION    6U

#define ELFCLASS64    2U
#define ELFDATA2LSB   1U
#define EV_CURRENT    1U

#define ET_EXEC       2U

#define PT_LOAD       1U
#define PT_INTERP     3U

#define PF_X          (1U << 0)
#define PF_W          (1U << 1)
#define PF_R          (1U << 2)

typedef struct {
    UINT8  e_ident[16];
    UINT16 e_type;
    UINT16 e_machine;
    UINT32 e_version;
    UINT64 e_entry;
    UINT64 e_phoff;
    UINT64 e_shoff;
    UINT32 e_flags;
    UINT16 e_ehsize;
    UINT16 e_phentsize;
    UINT16 e_phnum;
    UINT16 e_shentsize;
    UINT16 e_shnum;
    UINT16 e_shstrndx;
} Elf64_Ehdr;

typedef struct {
    UINT32 p_type;
    UINT32 p_flags;
    UINT64 p_offset;
    UINT64 p_vaddr;
    UINT64 p_paddr;
    UINT64 p_filesz;
    UINT64 p_memsz;
    UINT64 p_align;
} Elf64_Phdr;

typedef char elf_chk_ehdr_size[(sizeof(Elf64_Ehdr) == 64U) ? 1 : -1];
typedef char elf_chk_phdr_size[(sizeof(Elf64_Phdr) == 56U) ? 1 : -1];

// Tracks allocated physical pages across PT_LOAD segments before final mapping
// so segments sharing a boundary page reuse the same frame without leaking.
typedef struct {
    UINT64 va;
    UINT64 phys;
    UINT64 flags;
} ElfPageEntry;

typedef struct {
    ElfPageEntry* items;
    UINT32        count;
    UINT32        cap;
} ElfPageMap;

static int pagemap_find_or_alloc(ElfPageMap* pm, UINT64 page_va,
                                 UINT64 flags, UINT64* out_phys) {
    if ((flags & VMM_FLAG_WRITE) && (flags & VMM_FLAG_EXEC)) {
        return EXEC_ERR_PERM;
    }

    for (UINT32 i = 0U; i < pm->count; i++) {
        if (pm->items[i].va == page_va) {
            UINT64 merged = pm->items[i].flags | flags;
            if ((merged & VMM_FLAG_WRITE) && (merged & VMM_FLAG_EXEC)) {
                return EXEC_ERR_PERM;
            }
            pm->items[i].flags = merged;
            *out_phys = pm->items[i].phys;
            return EXEC_OK;
        }
    }

    if (pm->count == pm->cap) {
        UINT32 new_cap = (pm->cap == 0U) ? 32U : (pm->cap * 2U);
        ElfPageEntry* next = (ElfPageEntry*)kmalloc((UINT64)new_cap * sizeof(ElfPageEntry));
        if (!next) return EXEC_ERR_NOMEM;
        if (pm->items) {
            memcpy(next, pm->items, (size_t)pm->count * sizeof(ElfPageEntry));
            kfree(pm->items);
        }
        pm->items = next;
        pm->cap   = new_cap;
    }

    UINT64 phys = pmm_alloc_page_zero();
    if (phys == 0ULL) return EXEC_ERR_NOMEM;

    pm->items[pm->count].va    = page_va;
    pm->items[pm->count].phys  = phys;
    pm->items[pm->count].flags = flags;
    pm->count++;

    *out_phys = phys;
    return EXEC_OK;
}

static int validate_ehdr(const Elf64_Ehdr* eh, UINT64 image_size) {
    if (eh->e_ident[0] != 0x7FU ||
        eh->e_ident[1] != 'E'   ||
        eh->e_ident[2] != 'L'   ||
        eh->e_ident[3] != 'F') {
        return EXEC_ERR_FORMAT;
    }
    if (eh->e_ident[EI_CLASS]   != ELFCLASS64  ||
        eh->e_ident[EI_DATA]    != ELFDATA2LSB ||
        eh->e_ident[EI_VERSION] != EV_CURRENT) {
        return EXEC_ERR_FORMAT;
    }
    if (eh->e_type != ET_EXEC || eh->e_version != EV_CURRENT) {
        return EXEC_ERR_FORMAT;
    }
    if (eh->e_machine != ARCH_ELF_MACHINE) {
        return EXEC_ERR_ARCH;
    }
#if defined(__riscv)
    if (!cpu_riscv_abi_ok(cpu_caps.fp, eh->e_flags)) return EXEC_ERR_ABI;
#endif
    if (eh->e_ehsize < sizeof(Elf64_Ehdr) ||
        eh->e_phentsize != sizeof(Elf64_Phdr) ||
        eh->e_phnum == 0U || eh->e_phnum > ELF_MAX_PHDRS) {
        return EXEC_ERR_FORMAT;
    }
    if (eh->e_phoff < sizeof(Elf64_Ehdr) || eh->e_phoff > image_size) {
        return EXEC_ERR_RANGE;
    }

    UINT64 ph_bytes = (UINT64)eh->e_phnum * (UINT64)eh->e_phentsize;
    if (ph_bytes > (image_size - eh->e_phoff)) {
        return EXEC_ERR_RANGE;
    }
    if (eh->e_entry < EXEC_USER_VA_MIN || eh->e_entry >= ARCH_USER_LIMIT) {
        return EXEC_ERR_RANGE;
    }
    return EXEC_OK;
}

int elf64_load_memory(const void* image, UINT64 image_size, ExecImage* out) {
    if (!image || !out || image_size < sizeof(Elf64_Ehdr)) {
        return EXEC_ERR_INVAL;
    }
    if (image_size > EXEC_MAX_FILE_SIZE) {
        return EXEC_ERR_TOOLARGE;
    }

    const UINT8* bytes = (const UINT8*)image;
    Elf64_Ehdr eh;
    memcpy(&eh, bytes, sizeof(eh));

    int rc = validate_ehdr(&eh, image_size);
    if (rc != EXEC_OK) return rc;

    UINT64 stack_base       = EXEC_USER_STACK_TOP - (EXEC_USER_STACK_PAGES * PAGE_SIZE);
    UINT64 stack_guard_base = stack_base - PAGE_SIZE;

    // Pass 0: validate all PT_LOAD headers and cap total pages BEFORE allocating
    // page tables or physical frames.
    UINT64 total_pages = 0ULL;
    int    entry_ok    = 0;

    for (UINT16 i = 0U; i < eh.e_phnum; i++) {
        Elf64_Phdr ph;
        UINT64 ph_off = eh.e_phoff + ((UINT64)i * sizeof(Elf64_Phdr));
        memcpy(&ph, bytes + ph_off, sizeof(ph));

        if (ph.p_type == PT_INTERP) {
            return EXEC_ERR_FORMAT;  // No dynamic interpreter yet.
        }
        if (ph.p_type != PT_LOAD) continue;
        if (ph.p_memsz == 0ULL) {
            if (ph.p_filesz != 0ULL) return EXEC_ERR_RANGE;
            continue;
        }
        if (ph.p_filesz > ph.p_memsz) {
            return EXEC_ERR_RANGE;
        }
        if (ph.p_offset > image_size || ph.p_filesz > (image_size - ph.p_offset)) {
            return EXEC_ERR_RANGE;
        }
        if (ph.p_vaddr < EXEC_USER_VA_MIN || ph.p_vaddr >= ARCH_USER_LIMIT ||
            ph.p_memsz > (ARCH_USER_LIMIT - ph.p_vaddr)) {
            return EXEC_ERR_RANGE;
        }
        if ((ph.p_flags & PF_W) && (ph.p_flags & PF_X)) {
            return EXEC_ERR_PERM;
        }

        UINT64 page_start = ph.p_vaddr & ~(PAGE_SIZE - 1ULL);
        UINT64 page_end   = (ph.p_vaddr + ph.p_memsz + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        if (page_end <= page_start) {
            return EXEC_ERR_RANGE;
        }

        // Reserve the user stack, its guard page and the full heap range.
        if ((page_start < EXEC_USER_STACK_TOP && stack_guard_base < page_end) ||
            (page_start < SYS_HEAP_LIMIT && SYS_HEAP_BASE < page_end)) {
            return EXEC_ERR_RANGE;
        }

        UINT64 seg_pages = (page_end - page_start) / PAGE_SIZE;
        if (seg_pages > ELF_MAX_IMAGE_PAGES ||
            seg_pages > (ELF_MAX_IMAGE_PAGES - total_pages)) {
            return EXEC_ERR_TOOLARGE;
        }
        total_pages += seg_pages;

        if ((ph.p_flags & PF_X) != 0U &&
            eh.e_entry >= ph.p_vaddr &&
            (eh.e_entry - ph.p_vaddr) < ph.p_memsz) {
            entry_ok = 1;
        }
    }

    if (!entry_ok || total_pages == 0ULL) {
        return EXEC_ERR_FORMAT;
    }

    ElfPageMap pm;
    memset(&pm, 0, sizeof(pm));
    UINT32 mapped_count = 0U;

    UINT64 as_root = vmm_arch_user_create();
    if (as_root == 0ULL) return EXEC_ERR_NOMEM;

    // Pass 1: allocate zeroed frames and copy segment bytes (headers already validated).
    for (UINT16 i = 0U; i < eh.e_phnum; i++) {
        Elf64_Phdr ph;
        UINT64 ph_off = eh.e_phoff + ((UINT64)i * sizeof(Elf64_Phdr));
        memcpy(&ph, bytes + ph_off, sizeof(ph));

        if (ph.p_type != PT_LOAD || ph.p_memsz == 0ULL) continue;

        UINT64 seg_flags = VMM_FLAG_USER;
        if (ph.p_flags & PF_W) seg_flags |= VMM_FLAG_WRITE;
        if (ph.p_flags & PF_X) seg_flags |= VMM_FLAG_EXEC;

        UINT64 page_start   = ph.p_vaddr & ~(PAGE_SIZE - 1ULL);
        UINT64 page_end     = (ph.p_vaddr + ph.p_memsz + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        UINT64 seg_file_end = ph.p_vaddr + ph.p_filesz;

        for (UINT64 page_va = page_start; page_va < page_end; page_va += PAGE_SIZE) {
            UINT64 phys = 0ULL;
            rc = pagemap_find_or_alloc(&pm, page_va, seg_flags, &phys);
            if (rc != EXEC_OK) goto fail;

            UINT64 copy_lo = (ph.p_vaddr > page_va) ? ph.p_vaddr : page_va;
            UINT64 page_hi = page_va + PAGE_SIZE;
            UINT64 copy_hi = (seg_file_end < page_hi) ? seg_file_end : page_hi;

            if (copy_lo < copy_hi) {
                UINT64 src_off = ph.p_offset + (copy_lo - ph.p_vaddr);
                UINT64 dst_off = copy_lo - page_va;
                memcpy(exec_phys(phys + dst_off),
                       bytes + src_off,
                       (size_t)(copy_hi - copy_lo));
            }
        }
    }

    if (!entry_ok || pm.count == 0U) {
        rc = EXEC_ERR_FORMAT;
        goto fail;
    }

    // Pass 2: map each page once with its final merged attributes AFTER copying
    // data so AArch64 D-cache->I-cache flush and RISC-V fence.i see final code.
    for (UINT32 i = 0U; i < pm.count; i++) {
        if (!vmm_arch_user_map_4kb(as_root, pm.items[i].va,
                                   pm.items[i].phys, pm.items[i].flags)) {
            rc = EXEC_ERR_NOMEM;
            goto fail;
        }
        mapped_count++;
    }

    // Pass 3: allocate and map the guarded RW non-exec user stack.
    for (UINT64 i = 0ULL; i < EXEC_USER_STACK_PAGES; i++) {
        UINT64 sp_phys = pmm_alloc_page_zero();
        if (sp_phys == 0ULL) {
            rc = EXEC_ERR_NOMEM;
            goto fail;
        }
        UINT64 va = EXEC_USER_STACK_TOP - ((i + 1ULL) * PAGE_SIZE);
        if (!vmm_arch_user_map_4kb(as_root, va, sp_phys,
                                   VMM_FLAG_USER | VMM_FLAG_WRITE)) {
            pmm_free_page(sp_phys);
            rc = EXEC_ERR_NOMEM;
            goto fail;
        }
    }

    out->format       = IMAGE_ELF64;
    out->abi          = ABI_JOS;
    out->program_entry = eh.e_entry;
    out->as_root_phys = as_root;
    out->entry        = eh.e_entry;
    out->user_sp      = EXEC_USER_STACK_TOP;
    out->image_pages  = pm.count;
    out->stack_pages  = (UINT32)EXEC_USER_STACK_PAGES;

    kfree(pm.items);
    return EXEC_OK;

fail:
    for (UINT32 i = mapped_count; i < pm.count; i++) {
        if (pm.items[i].phys != 0ULL) {
            pmm_free_page(pm.items[i].phys);
        }
    }
    if (pm.items) {
        kfree(pm.items);
    }
    vmm_arch_user_destroy(as_root);
    return rc;
}
