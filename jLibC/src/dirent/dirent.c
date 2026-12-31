// File: ./jLibC/src/dirent/dirent.c
// ==============================================================================
// jLibC Directory Traversal Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements opaque DIR streams and POSIX directory iteration on
//              top of the jOS syscall ABI (sys_open, sys_fstat, sys_readdir,
//              sys_close) and internal errno translation helpers.
// ==============================================================================

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

// ==============================================================================
// 0. INTERNAL STREAM LAYOUT & TRANSLATION HELPERS
// ==============================================================================

struct _JLIBC_DIR {
    int           fd;      // Underlying open directory file descriptor.
    long          index;   // Logical entry position returned by telldir().
    struct dirent entry;   // Stream-owned storage returned by readdir().
};

static unsigned char dirent_node_to_dtype(UINT32 node_type) {
    switch (node_type) {
        case SYS_NODE_FILE: return DT_REG;
        case SYS_NODE_DIR:  return DT_DIR;
        case SYS_NODE_DEV:  return DT_CHR;
        case SYS_NODE_PIPE: return DT_FIFO;
        default:            return DT_UNKNOWN;
    }
}

static void dirent_fill_from_sys(const SysDirent* src, struct dirent* dst,
                                 off_t next_off) {
    size_t max_copy = SYS_NAME_MAX;
    if (max_copy >= _JLIBC_DIRENT_NAME_MAX) {
        max_copy = _JLIBC_DIRENT_NAME_MAX - 1U;
    }

    // Bounded manual scan avoids relying on POSIX strnlen() under strict C11.
    size_t name_len = 0U;
    while (name_len < max_copy && src->name[name_len] != '\0') {
        name_len++;
    }

    memset(dst, 0, sizeof(*dst));
    dst->d_ino    = (ino_t)src->ino;
    dst->d_off    = next_off;
    dst->d_reclen = (unsigned short)sizeof(*dst);
    dst->d_type   = dirent_node_to_dtype(src->type);
    memcpy(dst->d_name, src->name, name_len);
    dst->d_name[name_len] = '\0';
}


// ==============================================================================
// 1. DIRECTORY STREAM OPERATIONS
// ==============================================================================

DIR* fdopendir(int fd) {
    if (fd < 0) {
        errno = EBADF;
        return NULL;
    }

    SysStat st;
    long rc = sys_fstat(fd, &st);
    if (rc < 0) {
        (void)__jlibc_fail(rc);
        return NULL;
    }
    if (st.type != SYS_NODE_DIR) {
        errno = ENOTDIR;
        return NULL;
    }

    // A caller may already have consumed entries on this descriptor.
    off_t position = lseek(fd, 0, SEEK_CUR);
    if (position < 0) return NULL;
    DIR* dirp = (DIR*)calloc(1U, sizeof(DIR));
    if (!dirp) {
        errno = ENOMEM;
        return NULL;
    }

    dirp->fd    = fd;
    dirp->index = (long)position;
    return dirp;
}

DIR* opendir(const char* name) {
    if (!name) {
        errno = EFAULT;
        return NULL;
    }
    if (name[0] == '\0') {
        errno = ENOENT;
        return NULL;
    }

    long fd = sys_open(name, SYS_O_RDONLY);
    if (fd < 0) {
        (void)__jlibc_fail(fd);
        return NULL;
    }

    DIR* dirp = fdopendir((int)fd);
    if (!dirp) {
        int saved_errno = errno;
        (void)sys_close((int)fd);
        errno = saved_errno;
        return NULL;
    }
    return dirp;
}

struct dirent* readdir(DIR* dirp) {
    if (!dirp || dirp->fd < 0) {
        errno = EBADF;
        return NULL;
    }

    SysDirent sys_ent;
    memset(&sys_ent, 0, sizeof(sys_ent));

    long rc = sys_readdir(dirp->fd, &sys_ent);
    if (rc < 0) {
        (void)__jlibc_fail(rc);
        return NULL;
    }
    if (rc == 0) {
        // End of directory: leave errno untouched per POSIX.
        return NULL;
    }

    dirp->index++;
    dirent_fill_from_sys(&sys_ent, &dirp->entry, (off_t)dirp->index);
    return &dirp->entry;
}

int closedir(DIR* dirp) {
    if (!dirp || dirp->fd < 0) {
        errno = EBADF;
        return -1;
    }

    long rc = sys_close(dirp->fd);
    dirp->fd = -1;
    free(dirp);
    return (rc < 0) ? (int)__jlibc_fail(rc) : 0;
}

void rewinddir(DIR* dirp) {
    if (!dirp || dirp->fd < 0) {
        return;
    }

    int saved_errno = errno;
    if (lseek(dirp->fd, 0, SEEK_SET) == 0) {
        dirp->index = 0L;
    }
    errno = saved_errno;
}

long telldir(DIR* dirp) {
    if (!dirp || dirp->fd < 0) {
        errno = EBADF;
        return -1L;
    }
    return dirp->index;
}

void seekdir(DIR* dirp, long loc) {
    if (!dirp || dirp->fd < 0 || loc < 0L) {
        return;
    }

    int saved_errno = errno;
    if (lseek(dirp->fd, (off_t)loc, SEEK_SET) == (off_t)loc) {
        dirp->index = loc;
    }
    errno = saved_errno;
}

int dirfd(DIR* dirp) {
    if (!dirp || dirp->fd < 0) {
        errno = EBADF;
        return -1;
    }
    return dirp->fd;
}