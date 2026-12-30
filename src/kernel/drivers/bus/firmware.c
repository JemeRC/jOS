#include <drivers/bus/discovery.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/vmm.h>

static int checksum(const UINT8* p, size_t len) {
    UINT8 sum = 0;
    for (size_t i = 0; i < len; i++) sum += p[i];
    return !sum;
}

// All jOS targets are little-endian. Copy packed, potentially unaligned fields.
int acpi_root(const UINT8* p, size_t n, UINT64* root, UINT32* width) {
    if (!p || !root || !width || n < 20 || memcmp(p, "RSD PTR ", 8) || !checksum(p, 20))
        return 0;
    UINT64 addr = 0;
    if (p[15] >= 2) {
        if (n < 36) return 0;
        UINT32 length;
        memcpy(&length, p + 20, 4);
        if (length < 36 || length > n || !checksum(p, length)) return 0;
        memcpy(&addr, p + 24, 8);
    }
    *width = addr ? 8 : 4;
    if (!addr) memcpy(&addr, p + 16, 4);
    *root = addr;
    return addr != 0;
}

int acpi_table(const UINT8* p, size_t n, const char* signature) {
    if (!p || !signature || n < 36 || memcmp(p, signature, 4)) return 0;
    UINT32 size;
    memcpy(&size, p + 4, 4);
    return size >= 36 && size <= n && checksum(p, size);
}

static UINT32 be32(const UINT8* p) {
    return ((UINT32)p[0] << 24) | ((UINT32)p[1] << 16) | (p[2] << 8) | p[3];
}

static UINT64 cells(const UINT8* p, UINT32 count) {
    return count == 1 ? be32(p) : ((UINT64)be32(p) << 32) | be32(p+4);
}

typedef struct {
    UINT32 ac, sc;
    int enabled, identity, virtio, children;
    MmioRange reg;
} Node;

static int property(Node* node, const Node* parent, const char* name, const UINT8* val, UINT32 n) {
    if (!strcmp(name, "#address-cells") || !strcmp(name, "#size-cells")) {
        if (n != 4) return 0;
        if (name[1] == 'a') node->ac = be32(val);
        else node->sc = be32(val);
    } else if (!strcmp(name, "status")) {
        node->enabled &= (n == 3 && !memcmp(val, "ok", 3)) ||
                         (n == 5 && !memcmp(val, "okay", 5));
    } else if (!strcmp(name, "ranges")) {
        node->identity = !n;
    } else if (!strcmp(name, "compatible")) {
        for (UINT32 i = 0; i < n;) {
            const char* s = (const char*)val + i;
            size_t len = strnlen(s, n - i);
            if (len == n - i) return 0;
            if (!strcmp(s, "virtio,mmio")) node->virtio = 1;
            i += (UINT32)len + 1;
        }
    } else if (!strcmp(name, "reg") && parent && parent->ac >= 1 && parent->ac <= 2 &&
               parent->sc >= 1 && parent->sc <= 2 && n == 4*(parent->ac + parent->sc)) {
        node->reg.addr = cells(val, parent->ac);
        node->reg.length = cells(val + 4*parent->ac, parent->sc);
    }
    return 1;
}

// FDT v17. Only root addresses and identity-mapped buses are usable here.
// The caller must discard the entire result on failure, before touching MMIO.
int fdt_virtio(const UINT8* p, size_t available, TransportList* out) {
    if (!p || !out || available < 40 || be32(p) != 0xd00dfeed) return 0;
    out->count = 0;
    UINT32 n = be32(p+4), off = be32(p+8), names = be32(p+12);
    UINT32 ns = be32(p+32), size = be32(p+36);
    if (n > available || n > 16U*1024*1024 || be32(p+20) < 17 || be32(p+24) > 17 ||
        off < 40 || (off & 3) || (size & 3) || off > n || size > n-off ||
        names < off+size || names > n || ns > n-names) return 0;
    Node nodes[32];
    UINT32 depth = 0, end = off + size;
    int root = 0;
    while (off < end) {
        UINT32 token = be32(p+off);
        off += 4;
        if (token == 1) {
            if (depth == 32 || (!depth && root)) return 0;
            size_t len = strnlen((const char*)p+off, end-off);
            if (len == end-off || (!depth && len)) return 0;
            off += ((UINT32)len + 4) & ~3U;
            Node node = { .ac = 2, .sc = 1, .enabled = 1, .identity = !depth };
            if (depth) {
                Node* parent = &nodes[depth-1];
                parent->children = 1;
                node.enabled = parent->enabled && parent->identity;
            }
            nodes[depth++] = node;
            root = 1;
        } else if (token == 2) {
            if (!depth) return 0;
            Node* node = &nodes[--depth];
            if (node->enabled && node->virtio && node->reg.length) {
                if (out->count >= MAX_TRANSPORTS) return 0;
                out->ranges[out->count++] = node->reg;
            }
        } else if (token == 3) {
            if (!depth || nodes[depth-1].children || end-off < 8) return 0;
            UINT32 len = be32(p+off), key = be32(p+off+4);
            off += 8;
            if (len > end-off || key >= ns) return 0;
            const char* name = (const char*)p + names + key;
            if (strnlen(name, ns-key) == ns-key ||
                !property(&nodes[depth-1], depth > 1 ? &nodes[depth-2] : 0,
                          name, p+off, len)) return 0;
            off += (len + 3) & ~3U;
        } else if (token == 9) {
            return root && !depth && off == end;
        } else if (token != 4) return 0;
    }
    return 0;
}

// Only inspect existing direct mappings. A missing page cancels discovery.
const UINT8* firmware_bytes(const BootInfo* boot, UINT64 phys, UINT32 len) {
    if (!boot || phys < PAGE_SIZE || !len || phys > ~0ULL - PAGE_SIZE - len ||
        phys > ~0ULL - boot->HhdmOffset ||
        len > ~0ULL - boot->HhdmOffset - phys) return 0;
    for (UINT64 page = phys & ~(PAGE_SIZE-1); page < phys + len; page += PAGE_SIZE)
        if (vmm_virt_to_phys(boot->HhdmOffset + page) != page) return 0;
    return (const UINT8*)(boot->HhdmOffset + phys);
}
