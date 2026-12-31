// Recognition, CPU support and execution are separate decisions. The selected
// loader must still validate the complete image before creating a process.
#include <compat/registry.h>
#include <package.h>
#include <syscall_abi.h>

#define CPU_BIT(cpu) (1U << (cpu))
#define DESKTOP_CPUS (CPU_BIT(CPU_X64) | CPU_BIT(CPU_ARM64))
#define ALL_CPUS (DESKTOP_CPUS | CPU_BIT(CPU_RV64))

static const CompatProfile profiles[] = {
    [ABI_JOS]     = { ABI_JOS, "jOS", "ELF64", LOAD_ELF64, ALL_CPUS, "native" },
    [ABI_LINUX]   = { ABI_LINUX, "Linux", "ELF64", LOAD_ELF64, ALL_CPUS, "static subset" },
    [ABI_WINDOWS] = { ABI_WINDOWS, "Windows", "PE32+", LOAD_PE64, DESKTOP_CPUS, "console subset" },
    [ABI_DARWIN]  = { ABI_DARWIN, "macOS", "Mach-O", LOAD_NONE, 0, "detect only" },
    [ABI_ANDROID] = { ABI_ANDROID, "Android", "DEX/APK", LOAD_NONE, 0, "detect only" },
    [ABI_IOS]     = { ABI_IOS, "iOS", "Mach-O/IPA", LOAD_NONE, 0, "detect only" },
};

const CompatProfile* compat_profile(ProcessABI abi) {
    if ((unsigned)abi >= sizeof(profiles) / sizeof(*profiles)) return 0;
    return &profiles[abi];
}

int compat_available(const CompatProfile* profile, ImageCPU host) {
    return profile && profile->loader != LOAD_NONE && (unsigned)host < 32 &&
           (profile->cpu_mask & CPU_BIT(host)) != 0;
}

typedef struct { const UINT8* data; UINT64 size; } Snapshot;

static int read_snapshot(void* source, UINT64 off, UINT8* out, UINT32 len) {
    const Snapshot* s = source;
    if (off > s->size || len > s->size - off) return -1;
    for (UINT32 i = 0; i < len; ++i) out[i] = s->data[off + i];
    return 0;
}

ImageInfo compat_identify(const UINT8* data, UINT64 size) {
    ImageInfo info = image_probe(data, size);
    if (info.format == IMAGE_ZIP) {
        Snapshot file = { data, size };
        info.format = package_probe(read_snapshot, &file, size);
    }
    return info;
}

int compat_select(ImageInfo info, ImageCPU host, UINT32 flags, const CompatProfile** out) {
    if (!out) return EXEC_ERR_INVAL;
    *out = 0;
    if ((flags & SYS_SPAWN_LINUX) && info.format != IMAGE_ELF64) return EXEC_ERR_ABI;
    ProcessABI abi;
    switch (info.format) {
        case IMAGE_ELF64: abi = flags & SYS_SPAWN_LINUX ? ABI_LINUX : ABI_JOS; break;
        case IMAGE_PE64: abi = ABI_WINDOWS; break;
        case IMAGE_PE32: return EXEC_ERR_RUNTIME;
        case IMAGE_INSTALLER: return EXEC_ERR_INSTALLER;
        case IMAGE_MACH64:
            if (info.cpu != host) return EXEC_ERR_ARCH;
            return info.platform == PLATFORM_IOS ? EXEC_ERR_IOS : EXEC_ERR_MACH;
        case IMAGE_MACH_FAT: return EXEC_ERR_MACH;
        case IMAGE_IPA: return EXEC_ERR_IOS;
        case IMAGE_DEX:
        case IMAGE_APK: return EXEC_ERR_ANDROID;
        default: return EXEC_ERR_FORMAT;
    }
    if (info.cpu == CPU_UNKNOWN || info.cpu != host) return EXEC_ERR_ARCH;
    const CompatProfile* profile = compat_profile(abi);
    if (!compat_available(profile, host))
        return abi == ABI_WINDOWS ? EXEC_ERR_RUNTIME : EXEC_ERR_ARCH;
    *out = profile;
    return EXEC_OK;
}
