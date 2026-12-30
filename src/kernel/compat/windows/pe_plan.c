// Fixed-base PE32+ console profile. All file offsets and RVAs are decoded
// bytewise so the same parser works on targets with strict alignment.
#include <compat/windows/pe64.h>
#include <arch/user_abi.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <syscall_abi.h>
#include <winrt.h>

#define NAME(name) #name,
static const char* const exports[] = { WINRT_API(NAME) };

// Translate only file-backed bytes within one section. The IAT may be
// read-only at run time, but must never alias executable instructions.
static const UINT8* raw(const UINT8* file, const PePlan* p, UINT64 rva,
                        UINT32 bytes, int iat) {
    for (UINT32 i = 0; i < p->count; i++) {
        const PeSection* s = &p->sections[i];
        if (rva < s->rva || bytes > s->raw_size || bytes > s->size) continue;
        UINT64 delta = rva - s->rva;
        if (delta > s->raw_size - bytes || delta > s->size - bytes) continue;
        if (iat && (s->flags & PE_EXEC)) return 0;
        return file + s->offset + delta;
    }
    return 0;
}

static int kernel32(const UINT8* name) {
    static const char dll[] = "kernel32.dll";
    if (!name) return 0;
    for (UINT32 i = 0; i < sizeof(dll); i++) {
        UINT8 c = name[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != (UINT8)dll[i]) return 0;
    }
    return 1;
}

static int imports(const UINT8* data, PePlan* p, UINT32 dir, UINT32 size) {
    if (!dir && !size) return EXEC_OK;
    if (!dir || size < 20 || size > p->size || dir > p->size - size) return EXEC_ERR_RANGE;
    for (UINT32 k = 0; k < 32 && k * 20 <= size - 20; k++) {
        const UINT8* d = raw(data, p, dir + k * 20, 20, 0);
        if (!d) return EXEC_ERR_RANGE;
        UINT64 lookup = image_u32(d), iat = image_u32(d + 16);
        UINT32 dll = image_u32(d + 12);
        if (!lookup && !iat && !dll && !image_u64(d + 4)) return EXEC_OK;
        if (!kernel32(raw(data, p, dll, sizeof("kernel32.dll"), 0)))
            return EXEC_ERR_RUNTIME;
        if (!lookup) lookup = iat;
        if (!iat || ((lookup | iat) & 7)) return EXEC_ERR_FORMAT;
        for (;; lookup += 8, iat += 8) {
            const UINT8* thunk = raw(data, p, lookup, 8, 0);
            if (!thunk || !raw(data, p, iat, 8, 1)) return EXEC_ERR_RANGE;
            UINT64 name = image_u64(thunk);
            if (!name) break;
            if (name > 0xffffffffULL || p->bindings == PE_MAX_IMPORTS)
                return EXEC_ERR_RUNTIME; // Ordinal imports are unsupported.
            UINT32 slot = 0;
            for (; slot < sizeof(exports) / sizeof(exports[0]); slot++) {
                UINT32 n = (UINT32)strlen(exports[slot]) + 1U;
                const UINT8* s = raw(data, p, name + 2, n, 0); // Skip hint.
                if (s && !memcmp(s, exports[slot], n)) break;
            }
            if (slot == sizeof(exports) / sizeof(exports[0])) return EXEC_ERR_RUNTIME;
            p->imports[p->bindings].rva = (UINT32)iat;
            p->imports[p->bindings++].slot = slot;
        }
    }
    return EXEC_ERR_FORMAT; // No terminator inside the directory.
}

int pe64_plan(const UINT8* data, UINT64 size, ImageCPU target, PePlan* p) {
    if (!data || !p || size > EXEC_MAX_FILE_SIZE) return EXEC_ERR_INVAL;
    ImageInfo info = image_probe(data, size);
    if (info.format != IMAGE_PE64) return EXEC_ERR_FORMAT;
    if (info.cpu != target) return EXEC_ERR_ARCH;
    if (target != CPU_X64 && target != CPU_ARM64) return EXEC_ERR_RUNTIME;
    memset(p, 0, sizeof(*p));
    UINT64 nt = image_u32(data + 60);
    const UINT8* coff = data + nt + 4;
    p->count = image_u16(coff + 2);
    UINT32 optional = image_u16(coff + 16);
    UINT16 attrs = image_u16(coff + 18);
    UINT64 table = nt + 24 + optional;
    if (!p->count || p->count > PE_MAX_SECTIONS || optional < 112 ||
        table + p->count * 40 > size) return EXEC_ERR_FORMAT;
    const UINT8* opt = coff + 20;
    if (!(attrs & 2) || (attrs & 0x2000) || image_u16(opt + 68) != 3 ||
        image_u32(opt + 32) != PAGE_SIZE) return EXEC_ERR_RUNTIME;

    p->base = image_u64(opt + 24);
    p->size = image_u32(opt + 56);
    p->headers = image_u32(opt + 60);
    p->entry = image_u32(opt + 16);
    UINT32 align = image_u32(opt + 36);
    if (align < 512 || align > PAGE_SIZE || (align & (align - 1)) ||
        p->headers < table + p->count * 40 || p->headers > size ||
        p->headers > p->size || p->headers % align || p->size % PAGE_SIZE ||
        p->size > EXEC_MAX_FILE_SIZE || !p->base || (p->base & 65535) ||
        p->base > ARCH_USER_LIMIT - p->size) return EXEC_ERR_RANGE;
    UINT64 end = p->base + p->size;
    if ((p->base < EXEC_USER_STACK_TOP &&
         end > EXEC_USER_STACK_TOP - (EXEC_USER_STACK_PAGES + 1) * PAGE_SIZE) ||
        (p->base < SYS_HEAP_LIMIT && end > SYS_HEAP_BASE) ||
        (p->base < WINRT_LIMIT && end > WINRT_BASE)) return EXEC_ERR_RANGE;

    UINT32 dirs = image_u32(opt + 108);
    if (dirs > 16 || dirs > (optional - 112) / 8) return EXEC_ERR_FORMAT;
    // The preview has no TLS callbacks, delay loader or CLR host.
    for (UINT32 i = 0; i < dirs; i++)
        if ((i == 9 || i == 13 || i == 14) && image_u64(opt + 112 + i * 8))
            return EXEC_ERR_RUNTIME;

    int entry_ok = 0;
    UINT32 previous_end = p->headers;
    for (UINT32 i = 0; i < p->count; i++) {
        const UINT8* h = data + table + i * 40;
        PeSection* s = &p->sections[i];
        s->size = image_u32(h + 8);
        s->rva = image_u32(h + 12);
        s->raw_size = image_u32(h + 16);
        s->offset = image_u32(h + 20);
        s->flags = image_u32(h + 36);
        if (!s->size) s->size = s->raw_size;
        if (!s->size || s->rva % PAGE_SIZE || s->rva < previous_end ||
            s->rva >= p->size || s->size > p->size - s->rva) return EXEC_ERR_RANGE;
        if (s->raw_size && (s->offset < p->headers || s->offset % align ||
            s->offset > size || s->raw_size > size - s->offset)) return EXEC_ERR_RANGE;
        previous_end = s->rva + s->size;
        if ((s->flags & PE_EXEC) && (s->flags & PE_WRITE)) return EXEC_ERR_PERM;
        if ((s->flags & PE_EXEC) && p->entry >= s->rva && p->entry < previous_end &&
            p->entry - s->rva < s->raw_size) entry_ok = 1;
    }
    if (!entry_ok || (target == CPU_ARM64 && (p->entry & 3))) return EXEC_ERR_FORMAT;
    return dirs < 2 ? EXEC_OK : imports(data, p, image_u32(opt + 120), image_u32(opt + 124));
}
