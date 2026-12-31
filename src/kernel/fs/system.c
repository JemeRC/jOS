// Prepare a fresh system volume once. Reused volumes keep the user's files.
#include <arch/capabilities.h>
#include <fs/system.h>
#include <fs/devfs.h>
#include <fs/procfs.h>
#include <fs/tmpfs.h>
#include <lib/klog.h>
#include <lib/panic.h>
#include <lib/string.h>

// Each table emitted by embedded_user.S has one range per CpuFp value.
extern const UINT8 g_user_fp_max;
extern const UserImage g_init_images[], g_echo_images[], g_ls_images[], g_cat_images[];
extern const UserImage g_sleep_images[], g_sh_images[];
#if JOS_DEBUG
extern const UserImage g_hello_images[], g_abi_probe_images[];
extern const UINT8 g_pe_probe_start[], g_pe_probe_end[];
#endif

static int install_user_bin(const char* path, const UINT8* start, const UINT8* end) {
    if ((UINT64)end <= (UINT64)start) return VFS_ERR_INVAL;
    UINT64 size = (UINT64)end - (UINT64)start;
    VfsFile* f = 0;
    int rc = vfs_open(path, VFS_O_WRONLY | VFS_O_CREAT | VFS_O_EXCL, &f);
    if (rc != VFS_OK) return rc;
    long n = vfs_write(f, start, size);
    vfs_close(f);
    if (n == (long)size) return VFS_OK;
    vfs_unlink(path);
    return n < 0 ? (int)n : VFS_ERR_INVAL;
}

static int install_user_bins(void) {
    static const struct {
        const char* path;
        const UserImage* images;
    } bins[] = {
        { "/bin/echo", g_echo_images },
        { "/bin/ls", g_ls_images },
        { "/bin/cat", g_cat_images },
        { "/bin/sleep", g_sleep_images },
        { "/bin/sh", g_sh_images },
#if JOS_DEBUG
        { "/bin/hello", g_hello_images },
        { "/bin/abi-probe", g_abi_probe_images },
#endif
        { "/sbin/init", g_init_images },
    };
    int rc;
    for (UINT32 i = 0; i < sizeof(bins) / sizeof(bins[0]); i++) {
        UserImage image = bins[i].images[cpu_caps.user_fp];
        rc = install_user_bin(bins[i].path, image.start, image.end);
        if (rc != VFS_OK) {
            klog_error("boot", "[ERR] Cannot install %s (%d)", bins[i].path, rc);
            return 0;
        }
    }
#if JOS_DEBUG
    rc = install_user_bin("/bin/probe.exe", g_pe_probe_start, g_pe_probe_end);
    if (rc != VFS_OK) klog_error("boot", "[ERR] Cannot install /bin/probe.exe (%d)", rc);
    return rc == VFS_OK;
#else
    return 1;
#endif
}

static int ram_root(VfsNode* dev) {
    VfsNode* root = tmpfs_create_root();
    if (!root || vfs_mount("/",root) || vfs_mkdir("/dev") || vfs_mount("/dev",dev))
        PANIC("Cannot initialize RAM filesystem");
#if !JOS_DEBUG
    if (vfs_mkdir("/mnt") || vfs_mkdir("/tmp") || vfs_mkdir("/home")) return 0;
#endif
    if (vfs_mkdir("/bin") || vfs_mkdir("/sbin") || vfs_mkdir("/proc")) return 0;
    return install_user_bins();
}

#if !JOS_DEBUG
static int prepare_system(void) {
    // Install only on a dedicated volume containing exactly the empty
    // provisioning marker. Never reinstall over a damaged or partial system.
    VfsStat marker;
    int rc = vfs_stat("/JOS.NEW",&marker);
    if (rc == VFS_ERR_NOENT) return 1;
    if (rc || marker.type != VFS_NODE_FILE || marker.size) return 0;
    VfsFile* dir;
    if (vfs_open("/",VFS_O_RDONLY,&dir)) return 0;
    VfsDirent entry;
    int fresh = vfs_readdir(dir,&entry) == 1 && !strcmp(entry.name,"JOS.NEW") &&
                vfs_readdir(dir,&entry) == 0;
    vfs_close(dir);
    if (!fresh) return 0;

    static const char* const dirs[] = {
        "/bin", "/sbin", "/etc", "/home", "/var", "/dev", "/tmp", "/mnt", "/proc"
    };
    klog_info("boot","Installing jOS on a new root volume");
    for (unsigned i = 0; i < sizeof(dirs)/sizeof(dirs[0]); ++i) {
        rc = vfs_mkdir(dirs[i]);
        if (rc) {
            klog_error("boot","Cannot create %s (%d)",dirs[i],rc);
            return 0;
        }
    }
    if (!install_user_bins()) return 0;
    rc = vfs_sync();
    if (!rc) rc = vfs_unlink("/JOS.NEW");
    if (!rc) rc = vfs_sync();
    if (rc) klog_error("boot","Cannot finalize installed root (%d)",rc);
    return rc == 0;
}
#endif

static int mount_system_root(void) {
    cpu_caps.user_fp = cpu_select_fp(cpu_caps.fp,(CpuFp)g_user_fp_max);
    klog_info("cpu","%s, fp32=%u fp64=%u, user FP=%s", cpu_caps.arch,
              (unsigned)cpu_caps.fp32, (unsigned)cpu_caps.fp64, cpu_profile(cpu_caps.user_fp));
    vfs_init();
    // Device enumeration must precede root selection.
    VfsNode* dev = devfs_create_root();
#if JOS_DEBUG
    return ram_root(dev);
#else
    int rc = vfs_mount_root();
    if (rc != 1) {
        klog_warn("boot","No usable jOS root (%d), running in RAM. Files will be lost on reboot",rc);
        return ram_root(dev);
    }
    int ready = prepare_system();
    if (!ready) klog_error("boot","Root setup incomplete, preserving existing contents");
    VfsNode* tmp = tmpfs_create_root();
    if (!tmp || vfs_mount("/tmp",tmp) || vfs_mount("/dev",dev)) {
        klog_error("boot","Cannot mount /tmp or /dev");
        return 0;
    }
    klog_info("boot","Mounted FAT32 root");
    return ready;
#endif
}

int system_mount(void) {
    int ready = mount_system_root();
    if (ready && procfs_mount())
        klog_warn("boot", "Cannot mount /proc, continuing without process diagnostics");
    return ready;
}
