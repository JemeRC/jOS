#ifndef JOS_PACKAGE_H
#define JOS_PACKAGE_H

#include <image.h>

// Read a small slice from the shell's descriptor or exec's frozen snapshot.
// Zero means the complete request succeeded. Never extract or execute entries.
typedef int (*PackageRead)(void* source, UINT64 offset, UINT8* out, UINT32 len);

static inline int package_equal(const UINT8* p, const char* s, UINT32 len) {
    for (UINT32 i = 0; i < len; ++i)
        if (!s[i] || p[i] != (UINT8)s[i]) return 0;
    return !s[len];
}

enum { PKG_MANIFEST = 1, PKG_CODE = 2, PKG_PLIST = 4 };

static inline unsigned package_marker(const UINT8* p, UINT32 len) {
    if (package_equal(p, "AndroidManifest.xml", len)) return PKG_MANIFEST;
    if (package_equal(p, "classes.dex", len) ||
        package_equal(p, "resources.arsc", len)) return PKG_CODE;
    // Payload/<one nonempty name>.app/Info.plist
    if (len <= 23 || !package_equal(p, "Payload/", 8) ||
        !package_equal(p + len - 15, ".app/Info.plist", 15)) return 0;
    for (UINT32 i = 8; i < len - 15; ++i)
        if (!p[i] || p[i] == '/' || p[i] == '\\') return 0;
    return PKG_PLIST;
}

// EOCD can precede a 16-bit ZIP comment. Overlap windows by 21 bytes.
static inline UINT64 package_end(PackageRead read_at, void* src, UINT64 size, UINT8 end[22]) {
    UINT8 buf[512];
    UINT64 limit = size > 65557 ? size - 65557 : 0;
    UINT64 at = size;
    while (at - limit >= 22) {
        UINT32 len = at - limit > sizeof(buf) ? sizeof(buf) : (UINT32)(at - limit);
        at -= len;
        if (read_at(src, at, buf, len)) return 0;
        for (int i = (int)len - 22; i >= 0; --i) {
            if (image_u32(buf + i) != 0x06054b50 ||
                image_u16(buf + i + 20) != size - at - i - 22) continue;
            for (int j = 0; j < 22; ++j) end[j] = buf[i + j];
            return at + i;
        }
        at += 21;
    }
    return 0;
}

// A conservative hint for ordinary single-volume ZIP32 archives. Unreadable,
// ambiguous or unsupported layouts remain plain ZIP, including ZIP64.
static inline ImageFormat package_probe(PackageRead read_at, void* src, UINT64 size) {
    UINT8 tail[22], entry[46], local[30], name[256], other[256];
    if (!read_at || size < 52 || size > 0xffffffffULL) return IMAGE_ZIP;
    UINT64 end = package_end(read_at, src, size, tail);
    if (!end || image_u32(tail + 4)) return IMAGE_ZIP;
    UINT32 count = image_u16(tail + 10);
    UINT64 start = image_u32(tail + 16), at = start;
    if (!count || count > 4096 || image_u16(tail + 8) != count ||
        start + image_u32(tail + 12) != end) return IMAGE_ZIP;
    unsigned seen = 0;
    while (count--) {
        if (end - at < 46 || read_at(src, at, entry, 46) ||
            image_u32(entry) != 0x02014b50 || (image_u16(entry + 8) & 1) ||
            image_u16(entry + 34) || image_u32(entry + 20) == 0xffffffffU ||
            image_u32(entry + 24) == 0xffffffffU) return IMAGE_ZIP;
        UINT32 len = image_u16(entry + 28);
        UINT64 offset = image_u32(entry + 42);
        UINT64 next = at + 46 + len + image_u16(entry + 30) + image_u16(entry + 32);
        if (!len || next > end || offset + 30 + len > start) return IMAGE_ZIP;
        if (len <= sizeof(name)) {
            if (read_at(src, at + 46, name, len)) return IMAGE_ZIP;
            unsigned marker = package_marker(name, len);
            if (marker) {
                if (read_at(src, offset, local, 30) || image_u32(local) != 0x04034b50 ||
                    image_u32(local + 6) != image_u32(entry + 8) ||
                    image_u16(local + 26) != len ||
                    offset + 30 + len + image_u16(local + 28) + image_u32(entry + 20) > start ||
                    read_at(src, offset + 30, other, len)) return IMAGE_ZIP;
                for (UINT32 i = 0; i < len; ++i)
                    if (name[i] != other[i]) return IMAGE_ZIP;
                seen |= marker;
            }
        }
        at = next;
    }
    if (at != end) return IMAGE_ZIP;
    if (seen == (PKG_MANIFEST | PKG_CODE)) return IMAGE_APK;
    if (seen == PKG_PLIST) return IMAGE_IPA;
    return IMAGE_ZIP;
}

#endif
