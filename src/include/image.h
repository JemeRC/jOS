#ifndef JOS_IMAGE_H
#define JOS_IMAGE_H

#include <bootinfo.h>

// Content probe shared by the shell and exec. Recognition alone never
// authorizes mapping. Each loader validates the complete image separately.
typedef enum {
    IMAGE_UNKNOWN, IMAGE_ELF64, IMAGE_PE64, IMAGE_PE32, IMAGE_MACH64,
    IMAGE_MACH_FAT, IMAGE_COMPOUND, IMAGE_INSTALLER, IMAGE_ZIP,
    IMAGE_APK, IMAGE_IPA, IMAGE_DEX
} ImageFormat;

typedef enum { CPU_UNKNOWN, CPU_X64, CPU_ARM64, CPU_RV64, CPU_X86 } ImageCPU;
typedef enum { ABI_JOS, ABI_LINUX, ABI_WINDOWS, ABI_DARWIN, ABI_ANDROID, ABI_IOS } ProcessABI;
typedef enum { PLATFORM_UNKNOWN, PLATFORM_MACOS, PLATFORM_IOS } ImagePlatform;

typedef struct {
    ImageFormat format;
    ImageCPU cpu;
    ImagePlatform platform;
} ImageInfo;

static inline UINT16 image_u16(const UINT8* p) {
    return (UINT16)(p[0] | (p[1] << 8));
}

static inline UINT32 image_u32(const UINT8* p) {
    return image_u16(p) | ((UINT32)image_u16(p + 2) << 16);
}

static inline UINT64 image_u64(const UINT8* p) {
    return image_u32(p) | ((UINT64)image_u32(p + 4) << 32);
}

static inline UINT32 image_be32(const UINT8* p) {
    return ((UINT32)p[0] << 24) | ((UINT32)p[1] << 16) | (p[2] << 8) | p[3];
}

static inline ImageCPU mach_cpu(UINT32 type) {
    if (type == 0x01000007U) return CPU_X64;
    if (type == 0x0100000cU) return CPU_ARM64;
    return CPU_UNKNOWN;
}

// MSI, merge modules and patch creation databases share the same root CLSID.
static inline int image_installer_root(const UINT8* root) {
    return root[66] == 5 && image_u64(root + 80) == 0x000c1084ULL &&
           image_u64(root + 88) == 0x46000000000000c0ULL;
}

static inline UINT64 image_directory_offset(const UINT8* p) {
    UINT16 shift = image_u16(p + 30);
    if ((shift != 9 && shift != 12) || image_u16(p + 28) != 0xfffe) return 0;
    return ((UINT64)image_u32(p + 48) + 1) << shift;
}

// Only attribute a thin Mach-O to a platform when its entire load command
// list is present and consistent. Other Apple targets stay generic.
static inline ImagePlatform image_mach_platform(const UINT8* p, UINT64 n) {
    if (!p || n < 32) return PLATFORM_UNKNOWN;
    UINT32 count = image_u32(p + 16), left = image_u32(p + 20);
    if (left > n - 32 || count > left / 8 || count > 4096) return PLATFORM_UNKNOWN;
    ImagePlatform platform = PLATFORM_UNKNOWN;
    p += 32;
    while (count--) {
        if (left < 8) return PLATFORM_UNKNOWN;
        UINT32 cmd = image_u32(p), size = image_u32(p + 4);
        if (size < 8 || size > left || (size & 7)) return PLATFORM_UNKNOWN;
        ImagePlatform target = PLATFORM_UNKNOWN;
        if (cmd == 0x32) { // LC_BUILD_VERSION
            if (size < 24 || image_u32(p + 20) != (size - 24) / 8)
                return PLATFORM_UNKNOWN;
            UINT32 id = image_u32(p + 8);
            if (id == 1) target = PLATFORM_MACOS;
            else if (id == 2 || id == 7) target = PLATFORM_IOS;
            else return PLATFORM_UNKNOWN;
        } else if (cmd == 0x24 || cmd == 0x25) { // LC_VERSION_MIN_*
            if (size != 16) return PLATFORM_UNKNOWN;
            target = cmd == 0x24 ? PLATFORM_MACOS : PLATFORM_IOS;
        }
        if (target) {
            if (platform && target != platform) return PLATFORM_UNKNOWN;
            platform = target;
        }
        p += size;
        left -= size;
    }
    return left ? PLATFORM_UNKNOWN : platform;
}

static inline ImageInfo image_probe(const UINT8* p, UINT64 n) {
    ImageInfo info = {0};
    if (!p || n < 4) return info;
    UINT32 magic = image_u32(p);
    if (magic == 0x464c457f && n >= 64 && p[4] == 2 && p[5] == 1) {
        info.format = IMAGE_ELF64;
        switch (image_u16(p + 18)) {
            case 62:  info.cpu = CPU_X64; break;
            case 183: info.cpu = CPU_ARM64; break;
            case 243: info.cpu = CPU_RV64; break;
        }
    } else if (image_u16(p) == 0x5a4d && n >= 64) {
        UINT64 off = image_u32(p + 60);
        if (off < 64 || off > n - 26 || image_u32(p + off) != 0x4550) return info;
        UINT16 kind = image_u16(p + off + 24);
        if (kind == 0x20b) info.format = IMAGE_PE64;
        else if (kind == 0x10b) info.format = IMAGE_PE32;
        else return info;
        switch (image_u16(p + off + 4)) {
            case 0x8664: info.cpu = CPU_X64; break;
            case 0xaa64: info.cpu = CPU_ARM64; break;
            case 0x5064: info.cpu = CPU_RV64; break;
            case 0x014c: info.cpu = CPU_X86; break;
        }
    } else if (n >= 32 && (magic == 0xfeedfacf || magic == 0xcffaedfe)) {
        info.format = IMAGE_MACH64;
        if (magic == 0xfeedfacf) info.platform = image_mach_platform(p, n);
        info.cpu = mach_cpu(magic == 0xfeedfacf ? image_u32(p + 4) : image_be32(p + 4));
    } else if (n >= 8 && (magic == 0xbebafeca || magic == 0xbfbafeca)) {
        // The Java class magic is also CAFEBABE. Require a plausible slice table.
        UINT32 slices = image_be32(p + 4);
        UINT32 stride = magic == 0xbebafeca ? 20U : 32U;
        if (!slices || slices > 64 || slices > (n - 8) / stride) return info;
        for (UINT32 i = 0; i < slices; i++)
            if (mach_cpu(image_be32(p + 8 + i * stride)) != CPU_UNKNOWN)
                info.format = IMAGE_MACH_FAT;
    } else if (magic == 0x04034b50) {
        info.format = IMAGE_ZIP;
    } else if (n >= 112 && magic == 0x0a786564 && p[4] == '0' && !p[7] &&
               ((p[5] == '3' && (p[6] == '5' || (p[6] >= '7' && p[6] <= '9'))) ||
                (p[5] == '4' && p[6] == '0')) &&
               image_u32(p + 32) >= 112 && image_u32(p + 36) == 112 &&
               image_u32(p + 40) == 0x12345678) {
        info.format = IMAGE_DEX;
    } else if (n >= 512 && image_u64(p) == 0xe11ab1a1e011cfd0ULL) {
        info.format = IMAGE_COMPOUND;
        UINT64 off = image_directory_offset(p);
        if (off && off <= n - 128 && image_installer_root(p + off))
            info.format = IMAGE_INSTALLER;
    }
    return info;
}

#endif
