#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <compat/registry.h>
#include <syscall_abi.h>

static void check_profiles(void) {
    const CompatProfile* profile;
    assert(!compat_profile((ProcessABI)99));
    assert(!compat_available(compat_profile(ABI_JOS), CPU_UNKNOWN));
    for (ImageCPU host = CPU_X64; host <= CPU_RV64; ++host) {
        for (ImageCPU cpu = CPU_UNKNOWN; cpu <= CPU_X86; ++cpu) {
            ImageInfo info = { IMAGE_ELF64, cpu, PLATFORM_UNKNOWN };
            for (int linux_mode = 0; linux_mode <= 1; ++linux_mode) {
                int rc = compat_select(info, host, linux_mode ? SYS_SPAWN_LINUX : 0, &profile);
                assert(rc == (cpu == host ? EXEC_OK : EXEC_ERR_ARCH));
                if (!rc) {
                    assert(profile->loader == LOAD_ELF64);
                    assert(profile->abi == (linux_mode ? ABI_LINUX : ABI_JOS));
                } else assert(!profile);
            }
            info.format = IMAGE_PE64;
            assert(compat_select(info, host, SYS_SPAWN_LINUX, &profile) == EXEC_ERR_ABI);
            int rc = compat_select(info, host, 0, &profile);
            assert(rc == (cpu != host ? EXEC_ERR_ARCH :
                          host == CPU_RV64 ? EXEC_ERR_RUNTIME : EXEC_OK));
            if (!rc) assert(profile->abi == ABI_WINDOWS && profile->loader == LOAD_PE64);
            else assert(!profile);
        }
        assert(!compat_available(compat_profile(ABI_ANDROID), host));
        assert(!compat_available(compat_profile(ABI_DARWIN), host));
        assert(!compat_available(compat_profile(ABI_IOS), host));
    }
}

static void check_headers(void) {
    UINT8 header[112] = {0xcf,0xfa,0xed,0xfe, 12,0,0,1};
    const CompatProfile* profile;
    header[16] = 1;
    header[20] = 24;
    header[32] = 0x32;
    header[36] = 24;
    header[40] = 1;
    ImageInfo info = compat_identify(header, sizeof(header));
    assert(info.platform == PLATFORM_MACOS);
    assert(compat_select(info, CPU_ARM64, 0, &profile) == EXEC_ERR_MACH);
    header[40] = 2;
    info = compat_identify(header, sizeof(header));
    assert(info.platform == PLATFORM_IOS);
    assert(compat_select(info, CPU_ARM64, 0, &profile) == EXEC_ERR_IOS);
    assert(compat_select(info, CPU_X64, 0, &profile) == EXEC_ERR_ARCH);
    for (unsigned n = 0; n < 56; ++n)
        assert(compat_identify(header, n).platform == PLATFORM_UNKNOWN);
    header[36] = 0;
    assert(compat_identify(header, sizeof(header)).platform == PLATFORM_UNKNOWN);
    header[32] = 0x25;
    header[20] = header[36] = 16;
    assert(compat_identify(header, sizeof(header)).platform == PLATFORM_IOS);
    memset(header, 0, sizeof(header));
    memcpy(header, "dex\n039", 8);
    header[32] = header[36] = 112;
    memcpy(header + 40, "\x78\x56\x34\x12", 4);
    info = compat_identify(header, sizeof(header));
    assert(info.format == IMAGE_DEX);
    assert(compat_select(info, CPU_ARM64, 0, &profile) == EXEC_ERR_ANDROID && !profile);
    assert(compat_identify(header, 111).format == IMAGE_UNKNOWN);
    header[36] = 108;
    assert(compat_identify(header, sizeof(header)).format == IMAGE_UNKNOWN);
}

int main(int argc, char** argv) {
    check_profiles();
    check_headers();
    assert(argc == 3);
    FILE* file = fopen(argv[2], "rb");
    assert(file);
    static UINT8 bytes[131072];
    size_t n = fread(bytes, 1, sizeof(bytes), file);
    assert(n && feof(file));
    fclose(file);
    ImageFormat expected = !strcmp(argv[1], "apk") ? IMAGE_APK :
                           !strcmp(argv[1], "ipa") ? IMAGE_IPA : IMAGE_ZIP;
    ImageInfo info = compat_identify(bytes, n);
    assert(info.format == expected);
    const CompatProfile* profile;
    int rc = compat_select(info, CPU_ARM64, 0, &profile);
    assert(!profile && rc == (expected == IMAGE_IPA ? EXEC_ERR_IOS :
                              expected == IMAGE_APK ? EXEC_ERR_ANDROID : EXEC_ERR_FORMAT));
    return 0;
}
