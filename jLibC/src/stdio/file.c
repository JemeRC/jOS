// File: ./jLibC/src/stdio/file.c
// ==============================================================================
// jLibC Stream Lifecycle, Buffering & Filesystem Helpers Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Provides stdin/stdout/stderr, a heap-free static pool of FILE
//              objects, mode parsing aligned with jOS O_* flags, and POSIX
//              fileno()/fdopen() interoperability.
// ==============================================================================

#include "stdio_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <internal/syscalls.h>
#include <internal/errno_internal.h>

// ==============================================================================
// 0. STATIC STREAM POOL & STANDARD STREAMS
// ==============================================================================

unsigned char __jlibc_file_bufs[FOPEN_MAX][BUFSIZ];

FILE __jlibc_files[FOPEN_MAX] = {
    [0] = {
        .fd      = STDIN_FILENO,
        .flags   = JFILE_INUSE | JFILE_READ | JFILE_STATIC,
        .bufmode = _IOLBF,
        .buf     = __jlibc_file_bufs[0],
        .buf_cap = BUFSIZ
    },
    [1] = {
        .fd      = STDOUT_FILENO,
        .flags   = JFILE_INUSE | JFILE_WRITE | JFILE_STATIC,
        .bufmode = _IOLBF,
        .buf     = __jlibc_file_bufs[1],
        .buf_cap = BUFSIZ
    },
    [2] = {
        .fd      = STDERR_FILENO,
        .flags   = JFILE_INUSE | JFILE_WRITE | JFILE_STATIC,
        .bufmode = _IONBF,
        .buf     = __jlibc_file_bufs[2],
        .buf_cap = BUFSIZ
    }
};

FILE* stdin  = &__jlibc_files[0];
FILE* stdout = &__jlibc_files[1];
FILE* stderr = &__jlibc_files[2];

static unsigned int g_tmp_counter = 0U;
static char         g_tmpnam_buf[L_tmpnam];


// ==============================================================================
// 1. INTERNAL STREAM HELPERS
// ==============================================================================

int __jlibc_write_all(int fd, const unsigned char* data, size_t len) {
    size_t sent = 0U;
    while (sent < len) {
        ssize_t n = write(fd, data + sent, len - sent);
        if (n < 0) {
            return -1;
        }
        if (n == 0) {
            errno = EIO;
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

int __jlibc_flush_out(FILE* stream) {
    if (!(stream->flags & JFILE_DIRTY) || stream->wlen == 0U) {
        stream->wlen   = 0U;
        stream->flags &= ~JFILE_DIRTY;
        return 0;
    }

    size_t sent = 0;
    while (sent < stream->wlen) {
        ssize_t n = write(stream->fd, stream->buf + sent, stream->wlen - sent);
        if (n <= 0) {
            if (n == 0) errno = EIO;
            // Keep only the unsent suffix so a later fflush can retry.
            stream->wlen -= sent;
            memmove(stream->buf, stream->buf + sent, stream->wlen);
            stream->flags |= JFILE_ERR;
            return EOF;
        }
        sent += (size_t)n;
    }
    stream->wlen = 0;
    stream->flags &= ~JFILE_DIRTY;
    return 0;
}

void __jlibc_drop_read_buf(FILE* stream) {
    size_t unread = 0U;
    if (stream->flags & JFILE_READING) {
        unread = (stream->rlen - stream->rpos) + (stream->has_unget ? 1U : 0U);
    } else if (stream->has_unget) {
        unread = 1U;
    }

    if (unread > 0U && stream->fd >= 0) {
        // Rewind underlying file offset if seekable without clobbering errno.
        int saved_errno = errno;
        (void)lseek(stream->fd, -(off_t)unread, SEEK_CUR);
        errno = saved_errno;
    }

    stream->rpos      = 0U;
    stream->rlen      = 0U;
    stream->has_unget = 0;
    stream->flags    &= ~JFILE_READING;
}

int __jlibc_parse_mode(const char* mode, int* out_oflags,
                       unsigned int* out_jflags) {
    if (mode == NULL || mode[0] == '\0') {
        errno = EINVAL;
        return -1;
    }

    int          base_mode = 0;
    int          extra     = 0;
    unsigned int jflags    = 0U;

    switch (mode[0]) {
        case 'r':
            base_mode = O_RDONLY;
            jflags    = JFILE_READ;
            break;
        case 'w':
            base_mode = O_WRONLY;
            extra     = O_CREAT | O_TRUNC;
            jflags    = JFILE_WRITE;
            break;
        case 'a':
            base_mode = O_WRONLY;
            extra     = O_CREAT | O_APPEND;
            jflags    = JFILE_WRITE | JFILE_APPEND;
            break;
        default:
            errno = EINVAL;
            return -1;
    }

    int has_binary = 0;
    int has_plus = 0;
    int has_excl = 0;

    for (size_t i = 1U; mode[i] != '\0'; i++) {
        switch (mode[i]) {
            case '+':
                if (has_plus) {
                    errno = EINVAL;
                    return -1;
                }
                has_plus = 1;
                break;
            case 'b':
                if (has_binary) {
                    errno = EINVAL;
                    return -1;
                }
                has_binary = 1;
                break;
            case 'x':
                if (has_excl || mode[0] != 'w') {
                    errno = EINVAL;
                    return -1;
                }
                has_excl = 1;
                break;
            default:
                errno = EINVAL;
                return -1;
        }
    }

    if (has_plus) {
        base_mode = O_RDWR;
        jflags   |= (JFILE_READ | JFILE_WRITE);
    }
    if (has_excl) {
        extra |= O_EXCL;
    }

    *out_oflags = base_mode | extra;
    *out_jflags = jflags;
    return 0;
}

void __jlibc_init_stream(FILE* stream, size_t slot_idx, int fd,
                         unsigned int jflags, int bufmode, int keep_static) {
    unsigned int persist = keep_static ? JFILE_STATIC : 0U;

    stream->fd          = fd;
    stream->flags       = JFILE_INUSE | jflags | persist;
    stream->bufmode     = bufmode;
    stream->buf         = __jlibc_file_bufs[slot_idx];
    stream->buf_cap     = BUFSIZ;
    stream->rpos        = 0U;
    stream->rlen        = 0U;
    stream->wlen        = 0U;
    stream->has_unget   = 0;
    stream->unget_ch    = 0U;
}

void __jlibc_release_stream(FILE* stream) {
    if (stream->flags & JFILE_STATIC) {
        stream->fd          = -1;
        stream->flags       = JFILE_STATIC;
        stream->rpos        = 0U;
        stream->rlen        = 0U;
        stream->wlen        = 0U;
        stream->has_unget   = 0;
        return;
    }

    stream->fd          = -1;
    stream->flags       = 0U;
    stream->bufmode     = _IOFBF;
    stream->buf         = NULL;
    stream->buf_cap     = 0U;
    stream->rpos        = 0U;
    stream->rlen        = 0U;
    stream->wlen        = 0U;
    stream->has_unget   = 0;
}

FILE* __jlibc_alloc_stream(size_t* out_idx) {
    for (size_t i = 0U; i < FOPEN_MAX; i++) {
        if (!(__jlibc_files[i].flags & (JFILE_INUSE | JFILE_STATIC))) {
            *out_idx = i;
            return &__jlibc_files[i];
        }
    }
    errno = EMFILE;
    return NULL;
}

static size_t stream_slot_index(FILE* stream) {
    if (stream >= &__jlibc_files[0] && stream < &__jlibc_files[FOPEN_MAX]) {
        return (size_t)(stream - &__jlibc_files[0]);
    }
    return 0U;
}

static void format_tmp_name(char out[L_tmpnam], unsigned int pid_v,
                            unsigned int seq_v) {
    // Format: "/tmp_XXXXX_XXXXX" (16 chars + '\0' = 17 <= L_tmpnam).
    (void)snprintf(out, L_tmpnam, "/tmp_%05u_%05u",
                   pid_v % 100000U, seq_v % 100000U);
}


// ==============================================================================
// 2. FILE ACCESS, BUFFERING & FILESYSTEM HELPERS
// ==============================================================================

FILE* fopen(const char* restrict pathname, const char* restrict mode) {
    if (pathname == NULL) {
        errno = EINVAL;
        return NULL;
    }

    int          oflags = 0;
    unsigned int jflags = 0U;
    if (__jlibc_parse_mode(mode, &oflags, &jflags) < 0) {
        return NULL;
    }

    size_t idx = 0U;
    FILE*  f   = __jlibc_alloc_stream(&idx);
    if (f == NULL) {
        return NULL;
    }

    int fd = open(pathname, oflags, 0666);
    if (fd < 0) {
        return NULL;
    }

    __jlibc_init_stream(f, idx, fd, jflags, _IOFBF, 0);
    return f;
}

FILE* freopen(const char* restrict pathname, const char* restrict mode,
              FILE* restrict stream) {
    if (stream == NULL) {
        errno = EINVAL;
        return NULL;
    }

    int          keep_static = (stream->flags & JFILE_STATIC) != 0U;
    size_t       idx         = stream_slot_index(stream);
    int          old_fd      = stream->fd;
    unsigned int old_bufmode = (unsigned int)stream->bufmode;

    if (stream->flags & JFILE_DIRTY) {
        (void)__jlibc_flush_out(stream);
    }

    int          oflags = 0;
    unsigned int jflags = 0U;
    if (__jlibc_parse_mode(mode, &oflags, &jflags) < 0) {
        if (old_fd >= 0) {
            (void)close(old_fd);
        }
        __jlibc_release_stream(stream);
        return NULL;
    }

    if (pathname == NULL) {
        // Reuse only a compatible open file description. The access bits
        // cannot be changed by F_SETFL.
        int flags = fcntl(old_fd, F_GETFL);
        int requested = oflags & O_ACCMODE;
        if (flags >= 0 && ((oflags & O_EXCL) || (flags & requested) != requested)) {
            errno = EINVAL;
            flags = -1;
        }
        if (flags < 0 ||
            ((oflags & O_TRUNC) && ftruncate(old_fd, 0) < 0) ||
            fcntl(old_fd, F_SETFL, oflags & O_APPEND) < 0) {
            int saved = errno;
            if (old_fd >= 0) (void)close(old_fd);
            __jlibc_release_stream(stream);
            errno = saved;
            return NULL;
        }
        int saved = errno;
        (void)lseek(old_fd, 0, SEEK_SET);
        errno = saved;
        __jlibc_init_stream(stream, idx, old_fd, jflags, (int)old_bufmode,
                            keep_static);
        return stream;
    }

    if (old_fd >= 0) {
        (void)close(old_fd);
    }

    int new_fd = open(pathname, oflags, 0666);
    if (new_fd < 0) {
        __jlibc_release_stream(stream);
        return NULL;
    }

    __jlibc_init_stream(stream, idx, new_fd, jflags, (int)old_bufmode,
                        keep_static);
    return stream;
}

int fclose(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        errno = EBADF;
        return EOF;
    }

    int flush_rc = 0;
    if (stream->flags & JFILE_DIRTY) {
        flush_rc = __jlibc_flush_out(stream);
    }

    int close_rc = 0;
    if (stream->fd >= 0) {
        close_rc = close(stream->fd);
    }

    __jlibc_release_stream(stream);
    return (flush_rc == EOF || close_rc < 0) ? EOF : 0;
}

int fflush(FILE* stream) {
    if (stream == NULL) {
        int rc = 0;
        for (size_t i = 0U; i < FOPEN_MAX; i++) {
            FILE* f = &__jlibc_files[i];
            if ((f->flags & (JFILE_INUSE | JFILE_WRITE | JFILE_DIRTY)) ==
                (JFILE_INUSE | JFILE_WRITE | JFILE_DIRTY)) {
                if (__jlibc_flush_out(f) == EOF) {
                    rc = EOF;
                }
            }
        }
        return rc;
    }

    if (!(stream->flags & JFILE_INUSE)) {
        errno = EBADF;
        return EOF;
    }

    if (stream->flags & JFILE_DIRTY) {
        return __jlibc_flush_out(stream);
    }
    if ((stream->flags & JFILE_READING) || stream->has_unget) {
        // Synchronize the descriptor with the logical position for regular
        // files. Never discard console input that cannot be read again.
        SysStat st;
        long rc = sys_fstat(stream->fd, &st);
        if (rc < 0) return (int)__jlibc_fail(rc);
        if (st.type == SYS_NODE_FILE) __jlibc_drop_read_buf(stream);
    }
    return 0;
}

void setbuf(FILE* restrict stream, char* restrict buf) {
    if (buf != NULL) {
        (void)setvbuf(stream, buf, _IOFBF, BUFSIZ);
    } else {
        (void)setvbuf(stream, NULL, _IONBF, 0U);
    }
}

int setvbuf(FILE* restrict stream, char* restrict buf, int mode, size_t size) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        errno = EBADF;
        return -1;
    }
    if (stream->flags & JFILE_STARTED) {
        errno = EINVAL;
        return -1;
    }
    if (mode != _IOFBF && mode != _IOLBF && mode != _IONBF) {
        errno = EINVAL;
        return -1;
    }

    if (mode != _IONBF && buf != NULL && size == 0U) {
        errno = EINVAL;
        return -1;
    }
    stream->bufmode = mode;

    if (mode == _IONBF) {
        stream->flags  &= ~JFILE_USERBUF;
        stream->buf_cap = 0U;
        return 0;
    }

    if (buf != NULL) {
        stream->buf     = (unsigned char*)buf;
        stream->buf_cap = size;
        stream->flags  |= JFILE_USERBUF;
    } else {
        size_t idx      = stream_slot_index(stream);
        stream->buf     = __jlibc_file_bufs[idx];
        stream->buf_cap = BUFSIZ;
        stream->flags  &= ~JFILE_USERBUF;
    }

    stream->rpos = 0U;
    stream->rlen = 0U;
    stream->wlen = 0U;
    return 0;
}

int remove(const char* pathname) {
    if (!pathname) {
        errno = EFAULT;
        return -1;
    }
    long rc = sys_unlink(pathname);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}

int rename(const char* oldpath, const char* newpath) {
    if (oldpath == NULL || newpath == NULL) {
        errno = EFAULT;
        return -1;
    }
    long ret = sys_rename(oldpath, newpath);
    if (ret < 0L) {
        return (int)__jlibc_fail(ret);
    }
    return 0;
}

char* tmpnam(char* s) {
    char*        dst = (s != NULL) ? s : g_tmpnam_buf;
    unsigned int pid = (unsigned int)getpid();
    for (unsigned int attempt = 0; attempt < TMP_MAX; attempt++) {
        format_tmp_name(dst, pid, ++g_tmp_counter);
        SysStat st;
        long rc = sys_stat(dst, &st);
        if (rc == SYS_ERR_NOENT) return dst;
        if (rc < 0) {
            __jlibc_fail(rc);
            return NULL;
        }
    }
    errno = EEXIST;
    return NULL;
}

FILE* tmpfile(void) {
    size_t idx = 0U;
    FILE*  f   = __jlibc_alloc_stream(&idx);
    if (f == NULL) {
        return NULL;
    }

    unsigned int pid = (unsigned int)getpid();
    for (unsigned int attempt = 0U; attempt < TMP_MAX; attempt++) {
        char path[L_tmpnam];
        format_tmp_name(path, pid, ++g_tmp_counter);

        int fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) {
            // tmpfs keeps the open inode alive until the last close.
            // Removing the name immediately also handles abnormal exit.
            long rc = sys_unlink(path);
            if (rc < 0) {
                (void)close(fd);
                __jlibc_fail(rc);
                return NULL;
            }
            __jlibc_init_stream(f, idx, fd, JFILE_READ | JFILE_WRITE, _IOFBF, 0);
            return f;
        }
        if (errno != EEXIST) {
            return NULL;
        }
    }

    errno = EEXIST;
    return NULL;
}


// ==============================================================================
// 3. POSIX DESCRIPTOR INTEROPERABILITY
// ==============================================================================

int fileno(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE) || stream->fd < 0) {
        errno = EBADF;
        return -1;
    }
    return stream->fd;
}

FILE* fdopen(int fd, const char* mode) {
    if (fd < 0) {
        errno = EBADF;
        return NULL;
    }

    int          oflags = 0;
    unsigned int jflags = 0U;
    if (__jlibc_parse_mode(mode, &oflags, &jflags) < 0) {
        return NULL;
    }
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) return NULL;
    int access_mode = oflags & O_ACCMODE;
    if ((oflags & O_EXCL) || (flags & access_mode) != access_mode) {
        errno = EINVAL;
        return NULL;
    }

    size_t idx = 0U;
    FILE*  f   = __jlibc_alloc_stream(&idx);
    if (f == NULL) {
        return NULL;
    }

    if ((oflags & O_APPEND) && !(flags & O_APPEND) &&
        fcntl(fd, F_SETFL, flags | O_APPEND) < 0) return NULL;
    if (flags & O_APPEND) jflags |= JFILE_APPEND;
    __jlibc_init_stream(f, idx, fd, jflags, _IOFBF, 0);
    return f;
}
