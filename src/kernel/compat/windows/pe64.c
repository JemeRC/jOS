// The trusted ELF runtime owns the initial user stack. PE sections coexist
// in the same address space, mapped once at their preferred base.
#include <compat/windows/pe64.h>
#include <exec/elf64.h>
#include <arch/user_abi.h>
#include <lib/string.h>
#include <mm/kheap.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <winrt.h>

#if defined(__x86_64__) || defined(__aarch64__)
extern const UINT8 g_winrt_elf_start[], g_winrt_elf_end[];

static int map_range(ExecImage* out, const PePlan* p, const UINT8* data,
                     const PeSection* section, const UINT64* exports) {
    UINT64 flags = VMM_FLAG_USER;
    if (section->flags & PE_EXEC) flags |= VMM_FLAG_EXEC;
    if (section->flags & PE_WRITE) flags |= VMM_FLAG_WRITE;
    UINT32 bytes = section->raw_size < section->size ? section->raw_size : section->size;
    for (UINT32 pos = 0; pos < section->size; pos += PAGE_SIZE) {
        UINT64 frame = pmm_alloc_page_zero();
        if (!frame) return EXEC_ERR_NOMEM;
        UINT8* dst = exec_phys(frame);
        if (pos < bytes) {
            UINT32 n = bytes - pos;
            memcpy(dst, data + section->offset + pos, n < PAGE_SIZE ? n : PAGE_SIZE);
        }
        // Resolve imports before publishing the page, including read-only IATs.
        UINT32 rva = section->rva + pos;
        for (UINT32 i = 0; i < p->bindings; i++) {
            UINT32 at = p->imports[i].rva;
            if (at >= rva && at - rva <= PAGE_SIZE - 8)
                memcpy(dst + (at - rva), exports + p->imports[i].slot, 8);
        }
        if (!vmm_arch_user_map_4kb(out->as_root_phys, p->base + rva, frame, flags)) {
            pmm_free_page(frame);
            return EXEC_ERR_NOMEM;
        }
        out->image_pages++;
    }
    return EXEC_OK;
}

static int load_sections(const PePlan* p, const UINT8* data, ExecImage* out) {
    UINT64 table;
    if (out->entry != WINRT_BASE ||
        !vmm_arch_user_translate(out->as_root_phys, WINRT_EXPORTS, &table, 0))
        return EXEC_ERR_RUNTIME;
    const UINT64* exports = exec_phys(table);
    for (UINT32 i = 0; i < p->bindings; i++) {
        UINT64 va = exports[p->imports[i].slot];
        if (va < WINRT_BASE || va >= WINRT_EXPORTS) return EXEC_ERR_RUNTIME;
    }
    PeSection headers = { 0, p->headers, 0, p->headers, 0 };
    int rc = map_range(out, p, data, &headers, exports);
    for (UINT32 i = 0; i < p->count && rc == EXEC_OK; i++)
        rc = map_range(out, p, data, &p->sections[i], exports);
    return rc;
}

int pe64_load_memory(const UINT8* data, UINT64 size, ExecImage* out) {
    PePlan* p = kmalloc(sizeof(*p));
    if (!p) return EXEC_ERR_NOMEM;
    int rc = pe64_plan(data, size, ARCH_IMAGE_CPU, p);
    if (rc == EXEC_OK) {
        ExecImage rt;
        rc = elf64_load_memory(g_winrt_elf_start,
                               (UINT64)g_winrt_elf_end - (UINT64)g_winrt_elf_start, &rt);
        if (rc == EXEC_OK) {
            rc = load_sections(p, data, &rt);
            if (rc == EXEC_OK) {
                rt.format = IMAGE_PE64;
                rt.abi = ABI_WINDOWS;
                rt.program_entry = p->base + p->entry;
                *out = rt;
            } else {
                vmm_arch_user_destroy(rt.as_root_phys);
            }
        }
    }
    kfree(p);
    return rc;
}
#else
int pe64_load_memory(const UINT8* data, UINT64 size, ExecImage* out) {
    (void)data; (void)size; (void)out;
    return EXEC_ERR_RUNTIME;
}
#endif
