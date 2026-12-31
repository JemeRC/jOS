#include "sh.h"
#include <package.h>

const char* const sh_builtins[] = {
    "help", "pid", "exit", "cd", "pwd", "mkdir", "touch", "rm", "rmdir", "cp", "mv",
    "env", "export", "unset", "jobs", "wait", "kill", "ps", "history", "clear",
    "mount", "umount", "df", "sync",
    "uname", "cpuinfo", "uptime", "free", "file", 0
};

static int usage(const char* text) {
    u_puts("usage: ");
    u_puts(text);
    u_puts("\n");
    return 2;
}

static int change_dir(int argc, char** argv) {
    if (argc > 2) return usage("cd [directory | -]");
    const char* target = argc == 1 ? sh_var("HOME") : argv[1];
    int previous = target && !u_strcmp(target, "-");
    if (previous) target = sh_oldpwd;
    if (!target || !*target) return sh_error("cd", target, SYS_ERR_INVAL);
    long rc = sys_chdir(target);
    if (rc < 0) return sh_error("cd", target, rc);
    sh_copy(sh_oldpwd, sizeof(sh_oldpwd), sh_cwd);
    rc = sys_getcwd(sh_cwd, sizeof(sh_cwd));
    if (rc < 0) return sh_error("getcwd", 0, rc);
    if (previous) {
        u_puts(sh_cwd);
        u_puts("\n");
    }
    return 0;
}

static long edit_file(const char* op, const char* path) {
    if (!u_strcmp(op, "mkdir")) return sys_mkdir(path);
    if (!u_strcmp(op, "touch")) {
        long fd = sys_open(path, SYS_O_WRONLY | SYS_O_CREAT);
        return fd < 0 ? fd : sys_close((int)fd);
    }
    SysStat st;
    long rc = sys_stat(path, &st);
    if (rc < 0) return rc;
    if (!u_strcmp(op, "rmdir")) {
        if (st.type != SYS_NODE_DIR) return SYS_ERR_NOTDIR;
    } else if (st.type == SYS_NODE_DIR) return SYS_ERR_ISDIR;
    return sys_unlink(path);
}

// Create an independent copy. Never truncate an existing destination, even
// when different spellings of the same path are supplied.
static int copy_file(const char* src, const char* dst) {
    long in = sys_open(src, SYS_O_RDONLY);
    if (in < 0) return sh_error("cp", src, in);
    SysStat st;
    long rc = sys_fstat((int)in, &st);
    if (rc < 0 || st.type != SYS_NODE_FILE) {
        sys_close((int)in);
        return sh_error("cp", src, rc < 0 ? rc : SYS_ERR_INVAL);
    }
    long out = sys_open(dst, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_EXCL);
    if (out < 0) {
        sys_close((int)in);
        return sh_error("cp", dst, out);
    }
    // Bound a copy to the size seen on the open handle. A concurrent
    // truncation must not silently produce a successful partial copy.
    char data[4096];
    UINT64 remaining = st.size;
    const char* failed = dst;
    while (remaining) {
        long n = sys_read((int)in, data, remaining < sizeof(data) ? remaining : sizeof(data));
        if (n <= 0) {
            rc = n < 0 ? n : SYS_ERR_IO;
            failed = src;
            break;
        }
        rc = u_write_all((int)out, data, (UINT64)n);
        if (rc < 0) break;
        remaining -= (UINT64)n;
    }
    sys_close((int)in);
    long closed = sys_close((int)out);
    if (rc >= 0) rc = closed;
    if (rc < 0) {
        sys_unlink(dst);
        return sh_error("cp", failed, rc);
    }
    return 0;
}

// A directory target preserves each source basename. Only the VFS decides
// whether a name is available, including case-folded FAT32 aliases.
static int transfer_files(int argc, char** argv) {
    if (argc < 3) return usage("cp | mv <file> ... <destination>");
    const char* op = argv[0];
    const char* dest = argv[argc-1];
    UINT64 length = u_strlen(dest);
    if (!length) return sh_error(op, dest, SYS_ERR_INVAL);
    SysStat st;
    long rc = sys_stat(dest, &st);
    if (rc < 0 && rc != SYS_ERR_NOENT) return sh_error(op, dest, rc);
    int directory = !rc && st.type == SYS_NODE_DIR;
    if (!directory && (argc > 3 || dest[length-1] == '/'))
        return sh_error(op, dest, rc < 0 ? rc : SYS_ERR_NOTDIR);
    int status = 0;
    for (int i = 1; i < argc-1; ++i) {
        char path[SYS_PATH_MAX];
        const char* src = argv[i];
        const char* target = dest;
        if (directory) {
            const char* base = src;
            for (const char* p = src; *p; ++p)
                if (*p == '/') base = p+1;
            UINT64 sep = dest[length-1] != '/';
            if (!*base || length + sep + u_strlen(base) >= sizeof(path)) {
                status = sh_error(op, src, *base ? SYS_ERR_NAMETOOLONG : SYS_ERR_INVAL);
                continue;
            }
            sh_copy(path, sizeof(path), dest);
            if (sep) path[length] = '/';
            sh_copy(path+length+sep, sizeof(path)-length-sep, base);
            target = path;
        }
        if (!u_strcmp(op, "cp")) {
            if (copy_file(src, target)) status = 1;
        } else {
            rc = sys_rename(src, target);
            if (rc < 0) status = sh_error(op, rc == SYS_ERR_EXIST ? target : src, rc);
        }
    }
    return status;
}

static int environment(int argc, char** argv) {
    if (!u_strcmp(argv[0], "env")) {
        if (argc != 1) return usage("env");
        for (UINT32 i = 0; i < SYS_ENV_MAX; i++) {
            SysEnvVar pair;
            if (sys_env_get(i, &pair) < 0) return 1;
            if (!pair.name[0]) continue;
            u_puts(pair.name);
            u_puts("=");
            u_puts(pair.value);
            u_puts("\n");
        }
        u_puts("PWD=");
        u_puts(sh_cwd);
        u_puts("\n");
        return 0;
    }
    if (argc != 2) return usage("export NAME=value | unset NAME");
    char* key = argv[1];
    char* value = 0;
    if (!u_strcmp(argv[0], "export")) {
        value = key;
        while (*value && *value != '=') value++;
        if (!*value) return usage("export NAME=value");
        *value++ = 0;
    }
    if (!u_strcmp(key, "PWD") || !u_strcmp(key, "OLDPWD"))
        return sh_error(argv[0], key, SYS_ERR_ACCESS);
    long rc = sys_env_set(key, value);
    if (rc < 0) return sh_error(argv[0], key, rc);
    sh_env_refresh();
    return 0;
}

// Inspect bytes only. A filename extension never selects the execution ABI.
static int read_package(void* source, UINT64 offset, UINT8* out, UINT32 len) {
    int fd = *(int*)source;
    if (sys_seek(fd, (long)offset, SYS_SEEK_SET) != (long)offset) return -1;
    return sys_read(fd, out, len) == (long)len ? 0 : -1;
}

static int describe_file(const char* path) {
    static UINT8 head[4096];
    long fd = sys_open(path, SYS_O_RDONLY);
    if (fd < 0) return sh_error("file", path, fd);
    SysStat st;
    long err = sys_fstat((int)fd, &st);
    if (err < 0 || st.type != SYS_NODE_FILE) {
        sys_close((int)fd);
        return sh_error("file", path, err < 0 ? err : SYS_ERR_INVAL);
    }
    long n = sys_read((int)fd, head, sizeof(head));
    ImageInfo info = image_probe(head, n > 0 ? (UINT64)n : 0);
    if (info.format == IMAGE_ZIP) {
        int source = (int)fd;
        info.format = package_probe(read_package, &source, st.size);
    } else if (info.format == IMAGE_COMPOUND) {
        UINT64 off = image_directory_offset(head);
        UINT8 root[128];
        if (off && sys_seek((int)fd, (long)off, SYS_SEEK_SET) == (long)off &&
            sys_read((int)fd, root, sizeof(root)) == sizeof(root) && image_installer_root(root))
            info.format = IMAGE_INSTALLER;
    }
    sys_close((int)fd);
    if (n < 0) return sh_error("file", path, n);
    u_puts(path);
    u_puts(": ");
    switch (info.format) {
        case IMAGE_ELF64: u_puts("ELF64"); break;
        case IMAGE_PE64: u_puts("PE32+"); break;
        case IMAGE_PE32: u_puts("PE32"); break;
        case IMAGE_MACH64:
            u_puts("Mach-O 64");
            if (info.platform == PLATFORM_MACOS) u_puts(" macOS");
            if (info.platform == PLATFORM_IOS) u_puts(" iOS");
            break;
        case IMAGE_ZIP: u_puts("ZIP archive"); break;
        case IMAGE_APK: u_puts("Android APK package"); break;
        case IMAGE_DEX: u_puts("Android DEX bytecode"); break;
        case IMAGE_IPA: u_puts("iOS IPA package"); break;
        case IMAGE_MACH_FAT: u_puts("Mach-O universal"); break;
        case IMAGE_INSTALLER: u_puts("Windows Installer database (MSI/MSM/PCP)"); break;
        case IMAGE_COMPOUND: u_puts("compound document"); break;
        default: u_puts("data");
    }
    if (info.cpu == CPU_X64) u_puts(" x86_64");
    if (info.cpu == CPU_ARM64) u_puts(" aarch64");
    if (info.cpu == CPU_RV64) u_puts(" riscv64");
    if (info.cpu == CPU_X86) u_puts(" x86");
    u_puts("\n");
    return 0;
}

static int show_volumes(void) {
    for (UINT64 i = 0;; ++i) {
        SysFsInfo info;
        long rc = sys_call6(SYS_FSINFO,i,(UINT64)&info,0,0,0,0);
        if (rc < 0) return sh_error("df",0,rc);
        if (!rc) {
            if (!i) u_puts("No disk volumes mounted\n");
            return 0;
        }
        u_puts("/dev/");
        u_puts(info.device);
        u_puts(" ");
        u_puts(sys_fs_name(info.kind));
        u_puts(info.read_only ? " ro " : " rw ");
        sh_print_number((long)(info.free_bytes/1024));
        u_puts(" KiB free of ");
        sh_print_number((long)(info.bytes/1024));
        u_puts(" KiB on ");
        u_puts(info.path);
        u_puts("\n");
    }
}

int sh_builtin(int argc, char** argv) {
    const char* op = argv[0];
    if (!u_strcmp(op, "mount")) {
        if (argc == 1) return show_volumes();
        int ro = !u_strcmp(argv[1], "-r");
        if (argc != 3+ro) return usage("mount [-r] /dev/partition directory");
        long rc = sys_call6(SYS_MOUNT,(UINT64)argv[1+ro],(UINT64)argv[2+ro],ro,0,0,0);
        return rc < 0 ? sh_error(op,argv[2+ro],rc) : 0;
    }
    if (!u_strcmp(op, "umount")) {
        if (argc != 2) return usage("umount directory");
        long rc = sys_call6(SYS_UMOUNT,(UINT64)argv[1],0,0,0,0,0);
        return rc < 0 ? sh_error(op,argv[1],rc) : 0;
    }
    if (!u_strcmp(op, "df")) return argc == 1 ? show_volumes() : usage("df");
    if (!u_strcmp(op, "sync")) {
        if (argc != 1) return usage("sync");
        long rc = sys_call6(SYS_SYNC,0,0,0,0,0,0);
        return rc < 0 ? sh_error(op,0,rc) : 0;
    }
    if (!u_strcmp(op, "file")) return argc == 2 ? describe_file(argv[1]) : usage("file PATH");
    if (!u_strcmp(op, "cd")) return change_dir(argc, argv);
    if (!u_strcmp(op, "jobs") || !u_strcmp(op, "wait") || !u_strcmp(op, "kill"))
        return sh_jobs(argc, argv);
    if (!u_strcmp(op, "export") || !u_strcmp(op, "env") || !u_strcmp(op, "unset"))
        return environment(argc, argv);
    if (!u_strcmp(op, "mkdir") || !u_strcmp(op, "touch") ||
        !u_strcmp(op, "rm") || !u_strcmp(op, "rmdir")) {
        if (argc < 2) return usage("mkdir | touch | rm | rmdir <path> ...");
        int status = 0;
        for (int i = 1; i < argc; i++) {
            long rc = edit_file(op, argv[i]);
            if (rc < 0) status = sh_error(op, argv[i], rc);
        }
        return status;
    }
    if (!u_strcmp(op, "cp") || !u_strcmp(op, "mv")) return transfer_files(argc, argv);
    if (argc != 1) return usage(op);

    if (!u_strcmp(op, "help")) {
        u_puts("builtins:");
        for (UINT32 i = 0; sh_builtins[i]; i++) {
            u_puts(" ");
            u_puts(sh_builtins[i]);
        }
        u_puts("\nprograms: echo ls cat sleep sh (ls /bin for installed programs)\n"
               "Files: cp FILE... DIR or mv FILE... DIR. Existing files are kept.\n"
               "Use quotes, $NAME, ;, &, |, <, > and >>. Tab completes, arrows edit, Ctrl+C interrupts.\n"
               "Storage: mount [-r] /dev/vda1 /mnt, df, sync, umount /mnt\n"
               "Inspect: file /bin/sh, cat /proc/compat, cat /proc/mounts\n"
               "Debug boot only: file /bin/probe.exe, linux /bin/abi-probe\n"
               "Try: echo hello | cat > message; cat < message\n");
    } else if (!u_strcmp(op, "pwd")) {
        u_puts(sh_cwd);
        u_puts("\n");
    } else if (!u_strcmp(op, "pid")) {
        sh_print_number(sys_getpid());
        u_puts("\n");
    } else if (!u_strcmp(op, "history")) {
        sh_history();
    } else if (!u_strcmp(op, "clear")) {
        return sys_call6(SYS_CLEAR, 0, 0, 0, 0, 0, 0) < 0;
    } else if (!u_strcmp(op, "ps")) {
        return sys_call6(SYS_PS, 0, 0, 0, 0, 0, 0) < 0;
    } else if (!u_strcmp(op, "uptime")) {
        sh_print_number(sys_uptime_ms());
        u_puts(" ms\n");
    } else if (!u_strcmp(op, "free")) {
        sh_print_number(sys_call6(SYS_FREE_PAGES, 0, 0, 0, 0, 0, 0) * 4);
        u_puts(" KiB free\n");
    } else if (!u_strcmp(op, "cpuinfo")) {
        if (argc != 1) return usage("cpuinfo");
        long fd = sys_open("/dev/cpuinfo", SYS_O_RDONLY);
        if (fd < 0) return sh_error(op, "/dev/cpuinfo", fd);
        char buf[256];
        long n;
        while ((n = sys_read((int)fd, buf, sizeof(buf))) > 0) {
            n = u_write_all(1, buf, (UINT64)n);
            if (n < 0) break;
        }
        sys_close((int)fd);
        if (n < 0) return sh_error(op, "/dev/cpuinfo", n);
    } else if (!u_strcmp(op, "uname")) {
#if defined(__x86_64__)
        u_puts("jOS x86_64\n");
#elif defined(__aarch64__)
        u_puts("jOS aarch64\n");
#else
        u_puts("jOS riscv64\n");
#endif
    }
    return 0;
}
