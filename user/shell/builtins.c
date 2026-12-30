// File: ./user/shell/builtins.c
#include "sh.h"
#include <errno.h>
#include <fcntl.h>
#include <image.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char* const sh_builtins[] = {
    "help", "pid", "exit", "cd", "pwd", "mkdir", "touch", "rm", "rmdir", "cp", "mv",
    "env", "export", "unset", "jobs", "wait", "kill", "ps", "history", "clear",
    "uname", "uptime", "free", "file", NULL
};

static int usage(const char* text) {
    (void)sh_puts("usage: ");
    (void)sh_puts(text);
    (void)sh_puts("\n");
    return 2;
}

static int open_retry(const char* path, int flags, mode_t mode) {
    int fd;
    do {
        fd = open(path, flags, mode);
    } while (fd < 0 && errno == EINTR);
    return fd;
}

static ssize_t read_retry(int fd, void* buf, size_t len) {
    ssize_t n;
    do {
        n = read(fd, buf, len);
    } while (n < 0 && errno == EINTR);
    return n;
}

static int change_dir(int argc, char** argv) {
    if (argc > 2) return usage("cd [directory | -]");
    const char* target = (argc == 1) ? sh_var("HOME") : argv[1];
    int previous = target && (strcmp(target, "-") == 0);
    if (previous) target = sh_oldpwd;
    if (!target || !*target) return sh_errno("cd", target, EINVAL);
    if (chdir(target) < 0) return sh_errno("cd", target, errno);
    (void)sh_copy(sh_oldpwd, sizeof(sh_oldpwd), sh_cwd);
    if (!getcwd(sh_cwd, sizeof(sh_cwd))) return sh_errno("getcwd", NULL, errno);
    if (previous) {
        (void)sh_puts(sh_cwd);
        (void)sh_puts("\n");
    }
    return 0;
}

static int edit_file(const char* op, const char* path) {
    if (strcmp(op, "mkdir") == 0) {
        return mkdir(path, 0755) < 0 ? (errno ? errno : EIO) : 0;
    }
    if (strcmp(op, "touch") == 0) {
        int fd = open_retry(path, O_WRONLY | O_CREAT, 0644);
        if (fd < 0) return errno ? errno : EIO;
        return close(fd) < 0 ? (errno ? errno : EIO) : 0;
    }
    struct stat st;
    if (stat(path, &st) < 0) return errno ? errno : EIO;
    if (strcmp(op, "rmdir") == 0) {
        if (!S_ISDIR(st.st_mode)) return ENOTDIR;
        return rmdir(path) < 0 ? (errno ? errno : EIO) : 0;
    }
    if (S_ISDIR(st.st_mode)) return EISDIR;
    return unlink(path) < 0 ? (errno ? errno : EIO) : 0;
}

// Create an independent copy. Never truncate an existing destination, even
// when different spellings of the same path are supplied.
static int copy_file(const char* src, const char* dst) {
    struct stat st;
    if (stat(src, &st) < 0) return sh_errno("cp", src, errno);
    if (!S_ISREG(st.st_mode)) return sh_errno("cp", src, EINVAL);

    int in = open_retry(src, O_RDONLY, 0);
    if (in < 0) return sh_errno("cp", src, errno);

    int out = open_retry(dst, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (out < 0) {
        int err = errno;
        (void)close(in);
        return sh_errno("cp", dst, err);
    }

    char data[512];
    int err = 0;
    for (;;) {
        ssize_t n = read_retry(in, data, sizeof(data));
        if (n == 0) break;
        if (n < 0) {
            err = errno ? errno : EIO;
            break;
        }
        if (sh_write_all(out, data, (size_t)n) < 0) {
            err = errno ? errno : EIO;
            break;
        }
    }

    if (close(out) < 0 && !err) err = errno ? errno : EIO;
    (void)close(in);
    if (err) {
        (void)unlink(dst);
        return sh_errno("cp", dst, err);
    }
    return 0;
}

static int environment(int argc, char** argv) {
    if (strcmp(argv[0], "env") == 0) {
        if (argc != 1) return usage("env");
        for (uint32_t i = 0U; i < SYS_ENV_MAX; i++) {
            SysEnvVar pair;
            if (sys_env_get(i, &pair) < 0) return 1;
            if (!pair.name[0]) continue;
            (void)sh_puts(pair.name);
            (void)sh_puts("=");
            (void)sh_puts(pair.value);
            (void)sh_puts("\n");
        }
        (void)sh_puts("PWD=");
        (void)sh_puts(sh_cwd);
        (void)sh_puts("\n");
        return 0;
    }
    if (argc != 2) return usage("export NAME=value | unset NAME");
    char* key = argv[1];
    char* value = NULL;
    if (strcmp(argv[0], "export") == 0) {
        value = strchr(key, '=');
        if (!value) return usage("export NAME=value");
        *value++ = '\0';
    }
    if (strcmp(key, "PWD") == 0 || strcmp(key, "OLDPWD") == 0)
        return sh_errno(argv[0], key, EACCES);
    long rc = sys_env_set(key, value);
    if (rc < 0) return sh_error(argv[0], key, rc);
    sh_env_refresh();
    return 0;
}

// Inspect bytes only. A filename extension never selects the execution ABI.
static int describe_file(const char* path) {
    static UINT8 head[4096];
    int fd = open_retry(path, O_RDONLY, 0);
    if (fd < 0) return sh_errno("file", path, errno);

    struct stat st;
    if (fstat(fd, &st) < 0) {
        int err = errno;
        (void)close(fd);
        return sh_errno("file", path, err);
    }
    if (!S_ISREG(st.st_mode)) {
        (void)close(fd);
        return sh_errno("file", path, EINVAL);
    }

    ssize_t n = read_retry(fd, head, sizeof(head));
    if (n < 0) {
        int err = errno;
        (void)close(fd);
        return sh_errno("file", path, err);
    }

    ImageInfo info = image_probe(head, (UINT64)n);
    if (info.format == IMAGE_COMPOUND) {
        uint64_t off = image_directory_offset(head);
        UINT8 root[128];
        if (off > 0U && off <= (uint64_t)INT64_MAX &&
            lseek(fd, (off_t)off, SEEK_SET) == (off_t)off &&
            read_retry(fd, root, sizeof(root)) == (ssize_t)sizeof(root) &&
            image_installer_root(root)) {
            info.format = IMAGE_INSTALLER;
        }
    }
    (void)close(fd);

    (void)sh_puts(path);
    (void)sh_puts(": ");
    switch (info.format) {
        case IMAGE_ELF64:     (void)sh_puts("ELF64"); break;
        case IMAGE_PE64:      (void)sh_puts("PE32+"); break;
        case IMAGE_PE32:      (void)sh_puts("PE32"); break;
        case IMAGE_MACH64:    (void)sh_puts("Mach-O 64"); break;
        case IMAGE_MACH_FAT:  (void)sh_puts("Mach-O universal"); break;
        case IMAGE_INSTALLER: (void)sh_puts("Windows Installer database (MSI/MSM/PCP)"); break;
        case IMAGE_COMPOUND:  (void)sh_puts("compound document"); break;
        default:              (void)sh_puts("data"); break;
    }
    if (info.cpu == CPU_X64)   (void)sh_puts(" x86_64");
    if (info.cpu == CPU_ARM64) (void)sh_puts(" aarch64");
    if (info.cpu == CPU_RV64)  (void)sh_puts(" riscv64");
    if (info.cpu == CPU_X86)   (void)sh_puts(" x86");
    (void)sh_puts("\n");
    return 0;
}

int sh_builtin(int argc, char** argv) {
    const char* op = argv[0];
    if (strcmp(op, "file") == 0) return argc == 2 ? describe_file(argv[1]) : usage("file PATH");
    if (strcmp(op, "cd") == 0) return change_dir(argc, argv);
    if (strcmp(op, "jobs") == 0 || strcmp(op, "wait") == 0 || strcmp(op, "kill") == 0)
        return sh_jobs(argc, argv);
    if (strcmp(op, "export") == 0 || strcmp(op, "env") == 0 || strcmp(op, "unset") == 0)
        return environment(argc, argv);
    if (strcmp(op, "mkdir") == 0 || strcmp(op, "touch") == 0 ||
        strcmp(op, "rm") == 0 || strcmp(op, "rmdir") == 0) {
        if (argc < 2) return usage("mkdir | touch | rm | rmdir <path> ...");
        int status = 0;
        for (int i = 1; i < argc; i++) {
            int err = edit_file(op, argv[i]);
            if (err) status = sh_errno(op, argv[i], err);
        }
        return status;
    }
    if (strcmp(op, "cp") == 0 || strcmp(op, "mv") == 0) {
        if (argc != 3) return usage("cp | mv <file> <new-file>");
        if (strcmp(op, "cp") == 0) return copy_file(argv[1], argv[2]);
        if (rename(argv[1], argv[2]) < 0) {
            int err = errno;
            return sh_errno(op, err == EEXIST ? argv[2] : argv[1], err);
        }
        return 0;
    }
    if (argc != 1) return usage(op);

    if (strcmp(op, "help") == 0) {
        (void)sh_puts("builtins:");
        for (size_t i = 0U; sh_builtins[i]; i++) {
            (void)sh_puts(" ");
            (void)sh_puts(sh_builtins[i]);
        }
        (void)sh_puts("\nprograms: hello echo ls cat sleep sh\n"
                      "Use quotes, $NAME, ;, &, |, <, > and >>. Tab completes, arrows edit, Ctrl+C interrupts.\n"
                      "Inspect: file /bin/probe.exe (Windows preview on x86_64 and aarch64)\n"
                      "Linux ABI preview: linux /bin/abi-probe\n"
                      "Try: echo hello | cat > message; cat < message\n");
    } else if (strcmp(op, "pwd") == 0) {
        (void)sh_puts(sh_cwd);
        (void)sh_puts("\n");
    } else if (strcmp(op, "pid") == 0) {
        sh_print_number((long)getpid());
        (void)sh_puts("\n");
    } else if (strcmp(op, "history") == 0) {
        sh_history();
    } else if (strcmp(op, "clear") == 0) {
        return sys_call6(SYS_CLEAR, 0, 0, 0, 0, 0, 0) < 0;
    } else if (strcmp(op, "ps") == 0) {
        return sys_call6(SYS_PS, 0, 0, 0, 0, 0, 0) < 0;
    } else if (strcmp(op, "uptime") == 0) {
        sh_print_number(sys_uptime_ms());
        (void)sh_puts(" ms\n");
    } else if (strcmp(op, "free") == 0) {
        sh_print_number(sys_call6(SYS_FREE_PAGES, 0, 0, 0, 0, 0, 0) * 4);
        (void)sh_puts(" KiB free\n");
    } else if (strcmp(op, "uname") == 0) {
#if defined(__x86_64__)
        (void)sh_puts("jOS x86_64\n");
#elif defined(__aarch64__)
        (void)sh_puts("jOS aarch64\n");
#else
        (void)sh_puts("jOS riscv64\n");
#endif
    }
    return 0;
}