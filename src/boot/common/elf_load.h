// Freestanding ELF64 reader shared by BIOS, UEFI and the two virt boards.
#ifndef JOS_BOOT_ELF_LOAD_H
#define JOS_BOOT_ELF_LOAD_H

#include <bootinfo.h>
#include <elf.h>

// Match the kernel's link window and leave VMM_KSTACK_GUARD unmapped.
#define BOOT_KERNEL_BASE  0xFFFFFFFF80000000ULL
#define BOOT_KERNEL_LIMIT 0xFFFFFFFF90000000ULL

// Access words only at natural alignment, including with the ARM MMU off.
typedef __UINTPTR_TYPE__ BootWord __attribute__((may_alias));

static inline void boot_copy(void *dst, const void *src, UINT32 n) {
    UINT8 *d = dst;
    const UINT8 *s = src;
    if (!(((BootWord)d | (BootWord)s) & (sizeof(BootWord) - 1))) {
        while (n >= sizeof(BootWord)) {
            *(BootWord *)d = *(const BootWord *)s;
            d += sizeof(BootWord);
            s += sizeof(BootWord);
            n -= sizeof(BootWord);
        }
    }
    while (n--) *d++ = *s++;
}

static inline void boot_zero(void *dst, UINT32 n) {
    UINT8 *d = dst;
    while (n && ((BootWord)d & (sizeof(BootWord) - 1))) {
        *d++ = 0;
        --n;
    }
    while (n >= sizeof(BootWord)) {
        *(BootWord *)d = 0;
        d += sizeof(BootWord);
        n -= sizeof(BootWord);
    }
    while (n--) *d++ = 0;
}

typedef struct {
    void *ctx;
    int (*read)(void *ctx, UINT64 offset, void *dst, UINT32 size);
    UINT64 size;
} BootReader;

#define BOOT_PH_BATCH 8
typedef struct {
    Elf64_Ehdr header;
    Elf64_Phdr ph[BOOT_PH_BATCH];
    UINT64 base, end;
} BootPlan;

// Validate before allocating. Cache ordinary tables in one read. Larger ones
// are streamed in bounded batches and checked again before each write.
static int boot_segments(BootReader *file, BootPlan *plan, UINT8 *dest) {
    const Elf64_Ehdr *h = &plan->header;
    UINT64 base = 0, end = 0;
    UINT32 written = 0;
    int executable = 0;
    for (UINT32 i = 0; i < h->e_phnum; i += BOOT_PH_BATCH) {
        UINT32 count = h->e_phnum - i;
        if (count > BOOT_PH_BATCH) count = BOOT_PH_BATCH;
        if ((!dest || h->e_phnum > BOOT_PH_BATCH) &&
            !file->read(file->ctx, h->e_phoff + i * sizeof(Elf64_Phdr),
                        plan->ph, count * sizeof(Elf64_Phdr))) return 0;

        for (UINT32 j = 0; j < count; ++j) {
            const Elf64_Phdr *p = &plan->ph[j];
            if (p->p_type != PT_LOAD) continue;
            UINT64 addr = p->p_vaddr, size = p->p_filesz, align = p->p_align;
            if (size > p->p_memsz || p->p_offset > file->size ||
                size > file->size - p->p_offset) return 0;
            if (!p->p_memsz) continue;
            if (addr < BOOT_KERNEL_BASE || addr >= BOOT_KERNEL_LIMIT ||
                p->p_memsz > BOOT_KERNEL_LIMIT - addr || addr < end) return 0;
            if (align && ((align & (align - 1)) ||
                ((addr ^ p->p_offset) & (align - 1)))) return 0;

            if (!base) base = addr & ~4095ULL;
            end = addr + p->p_memsz;
            if ((p->p_flags & PF_X) && h->e_entry >= addr && h->e_entry < addr + size)
                executable = 1;
            if (dest) {
                if (base != plan->base || end > plan->end) return 0;
                UINT32 offset = (UINT32)(addr - base);
                // Zero only BSS, alignment gaps and the last page tail.
                boot_zero(dest + written, offset - written);
                if (size && !file->read(file->ctx, p->p_offset, dest + offset, (UINT32)size))
                    return 0;
                written = offset + (UINT32)size;
            }
        }
    }
    if (!executable) return 0;
    end = (end + 4095) & ~4095ULL;
    if (dest) {
        if (end != plan->end) return 0;
        boot_zero(dest + written, (UINT32)(end - base) - written);
    } else {
        plan->base = base;
        plan->end = end;
    }
    return 1;
}

static int boot_plan(BootReader *file, UINT16 machine, BootPlan *plan) {
    Elf64_Ehdr *h = &plan->header;
    if (file->size < sizeof(*h) || !file->read(file->ctx, 0, h, sizeof(*h))) return 0;
    if (h->e_ident[EI_MAG0] != ELFMAG0 || h->e_ident[EI_MAG1] != ELFMAG1 ||
        h->e_ident[EI_MAG2] != ELFMAG2 || h->e_ident[EI_MAG3] != ELFMAG3 ||
        h->e_ident[EI_CLASS] != ELFCLASS64 || h->e_ident[EI_DATA] != ELFDATA2LSB ||
        h->e_ident[EI_VERSION] != EV_CURRENT || h->e_version != EV_CURRENT ||
        h->e_machine != machine || h->e_type != ET_EXEC || h->e_ehsize != sizeof(*h) ||
        h->e_phentsize != sizeof(Elf64_Phdr) || h->e_phoff < sizeof(*h) ||
        h->e_phoff > file->size || h->e_phnum * sizeof(Elf64_Phdr) > file->size - h->e_phoff)
        return 0;
    return boot_segments(file, plan, 0);
}

static int boot_load(BootReader *file, BootPlan *plan, void *dest, UINT64 capacity) {
    return dest && capacity >= plan->end - plan->base && boot_segments(file, plan, dest);
}
#endif
