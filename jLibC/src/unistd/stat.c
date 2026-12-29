#include <sys/stat.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

static int export_stat(long rc, const SysStat* in, struct stat* out) {
    if (rc < 0) return (int)__jlibc_fail(rc);
    if (in->size > INT64_MAX) {
        errno = EOVERFLOW;
        return -1;
    }
    mode_t type;
    switch (in->type) {
        case SYS_NODE_FILE: type = S_IFREG; break;
        case SYS_NODE_DIR:  type = S_IFDIR; break;
        case SYS_NODE_PIPE: type = S_IFIFO; break;
        case SYS_NODE_DEV:  type = S_IFCHR; break;
        default: errno = EIO; return -1;
    }
    out->st_ino = in->ino;
    out->st_mode = type | (in->mode & 07777U);
    out->st_size = (off_t)in->size;
    return 0;
}

int stat(const char* path, struct stat* out) {
    if (!path || !out) {
        errno = EFAULT;
        return -1;
    }
    SysStat st;
    return export_stat(sys_stat(path, &st), &st, out);
}

int fstat(int fd, struct stat* out) {
    if (!out) {
        errno = EFAULT;
        return -1;
    }
    SysStat st;
    return export_stat(sys_fstat(fd, &st), &st, out);
}

int mkdir(const char* path, mode_t mode) {
    (void)mode;
    if (!path) {
        errno = EFAULT;
        return -1;
    }
    long rc = sys_mkdir(path);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}
