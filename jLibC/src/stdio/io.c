// File: ./jLibC/src/stdio/io.c
// ==============================================================================
// jLibC Character, Line, Binary, Positioning & Error Reporting Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements buffered fgetc/fputc/fgets/fputs/fread/fwrite,
//              fseek/ftell/fseeko/ftello, and stream error indicators.
// ==============================================================================

#include "stdio_internal.h"

#include <errno.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

// ==============================================================================
// 0. CHARACTER & LINE INPUT/OUTPUT
// ==============================================================================

static void flush_stdout_if_needed(FILE* stream) {
    if (stream == stdin && stdout != NULL &&
        (stdout->flags & (JFILE_INUSE | JFILE_WRITE | JFILE_DIRTY)) ==
            (JFILE_INUSE | JFILE_WRITE | JFILE_DIRTY) &&
        stdout->bufmode == _IOLBF) {
        (void)__jlibc_flush_out(stdout);
    }
}

int fgetc(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE) ||
        !(stream->flags & JFILE_READ)) {
        if (stream != NULL) {
            stream->flags |= JFILE_ERR;
        }
        errno = EBADF;
        return EOF;
    }

    stream->flags |= JFILE_STARTED;

    if (stream->has_unget) {
        stream->has_unget = 0;
        stream->flags    &= ~JFILE_EOF;
        return (int)stream->unget_ch;
    }

    if (stream->flags & JFILE_DIRTY) {
        if (__jlibc_flush_out(stream) == EOF) {
            return EOF;
        }
    }

    if (stream->rpos < stream->rlen) {
        return (int)stream->buf[stream->rpos++];
    }

    if (stream->flags & JFILE_EOF) return EOF;
    // Flush a pending prompt before the read can block, even without buffering.
    flush_stdout_if_needed(stream);
    if (stream->bufmode == _IONBF || stream->buf == NULL ||
        stream->buf_cap == 0U) {
        unsigned char ch = 0U;
        ssize_t n = read(stream->fd, &ch, 1U);
        if (n == 1) {
            return (int)ch;
        }
        if (n == 0) {
            stream->flags |= JFILE_EOF;
        } else {
            stream->flags |= JFILE_ERR;
        }
        return EOF;
    }

    ssize_t n = read(stream->fd, stream->buf, stream->buf_cap);
    if (n > 0) {
        stream->rlen   = (size_t)n;
        stream->rpos   = 1U;
        stream->flags |= JFILE_READING;
        return (int)stream->buf[0];
    }
    if (n == 0) {
        stream->flags |= JFILE_EOF;
    } else {
        stream->flags |= JFILE_ERR;
    }
    return EOF;
}

int getc(FILE* stream) {
    return fgetc(stream);
}

int getchar(void) {
    return fgetc(stdin);
}

int ungetc(int c, FILE* stream) {
    if (c == EOF || stream == NULL || !(stream->flags & JFILE_INUSE) ||
        !(stream->flags & JFILE_READ) || stream->has_unget) {
        return EOF;
    }

    stream->unget_ch  = (unsigned char)c;
    stream->has_unget = 1;
    stream->flags    &= ~JFILE_EOF;
    return (int)stream->unget_ch;
}

char* fgets(char* restrict s, int size, FILE* restrict stream) {
    if (s == NULL || size <= 0 || stream == NULL) {
        errno = EINVAL;
        return NULL;
    }
    if (size == 1) {
        s[0] = '\0';
        return s;
    }

    int i = 0;
    while (i < size - 1) {
        int ch = fgetc(stream);
        if (ch == EOF) {
            if (i == 0 || (stream->flags & JFILE_ERR)) {
                return NULL;
            }
            break;
        }
        s[i++] = (char)ch;
        if (ch == '\n') {
            break;
        }
    }
    s[i] = '\0';
    return s;
}

int fputc(int c, FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE) ||
        !(stream->flags & JFILE_WRITE)) {
        if (stream != NULL) {
            stream->flags |= JFILE_ERR;
        }
        errno = EBADF;
        return EOF;
    }

    stream->flags |= JFILE_STARTED;

    if ((stream->flags & JFILE_READING) || stream->has_unget) {
        __jlibc_drop_read_buf(stream);
    }

    unsigned char ch = (unsigned char)c;

    if (stream->bufmode == _IONBF || stream->buf == NULL ||
        stream->buf_cap == 0U) {
        if (__jlibc_write_all(stream->fd, &ch, 1U) < 0) {
            stream->flags |= JFILE_ERR;
            return EOF;
        }
        return (int)ch;
    }

    if (stream->wlen == stream->buf_cap && __jlibc_flush_out(stream) == EOF) {
        return EOF;
    }
    stream->buf[stream->wlen++] = ch;
    stream->flags              |= JFILE_DIRTY;

    if (stream->wlen >= stream->buf_cap ||
        (stream->bufmode == _IOLBF && ch == '\n')) {
        if (__jlibc_flush_out(stream) == EOF) {
            return EOF;
        }
    }
    return (int)ch;
}

int putc(int c, FILE* stream) {
    return fputc(c, stream);
}

int putchar(int c) {
    return fputc(c, stdout);
}

int fputs(const char* restrict s, FILE* restrict stream) {
    if (s == NULL || stream == NULL) {
        errno = EINVAL;
        return EOF;
    }

    size_t len = strlen(s);
    if (len == 0U) {
        return 0;
    }
    return (fwrite(s, 1U, len, stream) == len) ? 0 : EOF;
}

int puts(const char* s) {
    if (fputs(s, stdout) == EOF) {
        return EOF;
    }
    return (fputc('\n', stdout) == EOF) ? EOF : 0;
}


// ==============================================================================
// 1. DIRECT (BINARY) INPUT/OUTPUT
// ==============================================================================

size_t fread(void* restrict ptr, size_t size, size_t nmemb,
             FILE* restrict stream) {
    if (size == 0U || nmemb == 0U) {
        return 0U;
    }
    if (ptr == NULL || stream == NULL || !(stream->flags & JFILE_INUSE) ||
        !(stream->flags & JFILE_READ)) {
        if (stream != NULL) {
            stream->flags |= JFILE_ERR;
        }
        errno = (ptr == NULL) ? EINVAL : EBADF;
        return 0U;
    }
    if (nmemb > SIZE_MAX / size) {
        stream->flags |= JFILE_ERR;
        errno = EOVERFLOW;
        return 0U;
    }

    stream->flags |= JFILE_STARTED;

    if (stream->flags & JFILE_DIRTY) {
        if (__jlibc_flush_out(stream) == EOF) {
            return 0U;
        }
    }

    unsigned char* dst   = (unsigned char*)ptr;
    size_t         total = size * nmemb;
    size_t         done  = 0U;

    if (stream->has_unget) {
        dst[done++]       = stream->unget_ch;
        stream->has_unget = 0;
        stream->flags    &= ~JFILE_EOF;
    }

    while (done < total) {
        if (stream->rpos < stream->rlen) {
            size_t avail = stream->rlen - stream->rpos;
            size_t take  = total - done;
            if (take > avail) {
                take = avail;
            }
            memcpy(dst + done, stream->buf + stream->rpos, take);
            stream->rpos += take;
            done         += take;
            continue;
        }

        if (stream->flags & JFILE_EOF) break;
        flush_stdout_if_needed(stream);
        size_t rem = total - done;
        if (stream->bufmode == _IONBF || stream->buf == NULL ||
            stream->buf_cap == 0U || rem >= stream->buf_cap) {
            ssize_t n = read(stream->fd, dst + done, rem);
            if (n > 0) {
                done += (size_t)n;
                continue;
            }
            if (n == 0) {
                stream->flags |= JFILE_EOF;
            } else {
                stream->flags |= JFILE_ERR;
            }
            break;
        }

        ssize_t n = read(stream->fd, stream->buf, stream->buf_cap);
        if (n > 0) {
            stream->rlen   = (size_t)n;
            stream->rpos   = 0U;
            stream->flags |= JFILE_READING;
        } else {
            if (n == 0) {
                stream->flags |= JFILE_EOF;
            } else {
                stream->flags |= JFILE_ERR;
            }
            break;
        }
    }

    return done / size;
}

size_t fwrite(const void* restrict ptr, size_t size, size_t nmemb,
              FILE* restrict stream) {
    if (size == 0U || nmemb == 0U) {
        return 0U;
    }
    if (ptr == NULL || stream == NULL || !(stream->flags & JFILE_INUSE) ||
        !(stream->flags & JFILE_WRITE)) {
        if (stream != NULL) {
            stream->flags |= JFILE_ERR;
        }
        errno = (ptr == NULL) ? EINVAL : EBADF;
        return 0U;
    }
    if (nmemb > SIZE_MAX / size) {
        stream->flags |= JFILE_ERR;
        errno = EOVERFLOW;
        return 0U;
    }

    stream->flags |= JFILE_STARTED;

    if ((stream->flags & JFILE_READING) || stream->has_unget) {
        __jlibc_drop_read_buf(stream);
    }

    const unsigned char* src   = (const unsigned char*)ptr;
    size_t               total = size * nmemb;
    size_t               done  = 0U;

    if (stream->bufmode == _IONBF || stream->buf == NULL ||
        stream->buf_cap == 0U) {
        while (done < total) {
            ssize_t n = write(stream->fd, src + done, total - done);
            if (n <= 0) {
                if (n == 0) {
                    errno = EIO;
                }
                stream->flags |= JFILE_ERR;
                break;
            }
            done += (size_t)n;
        }
        return done / size;
    }

    if (stream->wlen == stream->buf_cap && __jlibc_flush_out(stream) == EOF) {
        return 0U;
    }
    while (done < total) {
        if (stream->bufmode == _IOLBF) {
            unsigned char ch = src[done];
            stream->buf[stream->wlen++] = ch;
            stream->flags              |= JFILE_DIRTY;
            done++;
            if (ch == '\n' || stream->wlen >= stream->buf_cap) {
                if (__jlibc_flush_out(stream) == EOF) {
                    return (done - 1U) / size;
                }
            }
            continue;
        }

        size_t rem = total - done;
        if (stream->wlen == 0U && rem >= stream->buf_cap) {
            ssize_t n = write(stream->fd, src + done, rem);
            if (n <= 0) {
                if (n == 0) {
                    errno = EIO;
                }
                stream->flags |= JFILE_ERR;
                break;
            }
            done += (size_t)n;
            continue;
        }

        size_t space = stream->buf_cap - stream->wlen;
        size_t take  = (rem < space) ? rem : space;
        memcpy(stream->buf + stream->wlen, src + done, take);
        stream->wlen  += take;
        stream->flags |= JFILE_DIRTY;
        done          += take;

        if (stream->wlen >= stream->buf_cap) {
            if (__jlibc_flush_out(stream) == EOF) {
                return (done - take) / size;
            }
        }
    }

    return done / size;
}


// ==============================================================================
// 2. FILE POSITIONING
// ==============================================================================

int fseeko(FILE* stream, off_t offset, int whence) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        errno = EBADF;
        return -1;
    }
    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) {
        errno = EINVAL;
        return -1;
    }

    if (stream->flags & JFILE_DIRTY) {
        if (__jlibc_flush_out(stream) == EOF) {
            return -1;
        }
    }

    off_t adj_offset = offset;
    if (whence == SEEK_CUR) {
        size_t unread = 0U;
        if (stream->flags & JFILE_READING) {
            unread = stream->rlen - stream->rpos;
        }
        if (stream->has_unget) {
            unread += 1U;
        }
        if (unread > INT64_MAX || offset < INT64_MIN + (off_t)unread) {
            errno = EOVERFLOW;
            return -1;
        }
        adj_offset -= (off_t)unread;
    }

    if (lseek(stream->fd, adj_offset, whence) < 0) {
        return -1;
    }

    stream->rpos      = 0U;
    stream->rlen      = 0U;
    stream->wlen      = 0U;
    stream->has_unget = 0;
    stream->flags    &= ~(JFILE_EOF | JFILE_READING | JFILE_DIRTY);
    return 0;
}

off_t ftello(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        errno = EBADF;
        return (off_t)-1;
    }

    off_t pos = lseek(stream->fd, 0, SEEK_CUR);
    if (pos < 0) {
        return (off_t)-1;
    }

    if (stream->flags & JFILE_DIRTY) {
        if (stream->flags & JFILE_APPEND) {
            struct stat st;
            if (fstat(stream->fd, &st) < 0) return -1;
            pos = st.st_size;
        }
        if (stream->wlen > (size_t)(INT64_MAX - pos)) {
            errno = EOVERFLOW;
            return -1;
        }
        return pos + (off_t)stream->wlen;
    }

    size_t unread = 0U;
    if (stream->flags & JFILE_READING) {
        unread = stream->rlen - stream->rpos;
    }
    if (stream->has_unget) {
        unread += 1U;
    }
    if ((off_t)unread > pos) {
        errno = EIO;
        return (off_t)-1;
    }
    return pos - (off_t)unread;
}

int fseek(FILE* stream, long offset, int whence) {
    return fseeko(stream, (off_t)offset, whence);
}

long ftell(FILE* stream) {
    off_t pos = ftello(stream);
    if (pos < 0) {
        return -1L;
    }
    if (pos > (off_t)LONG_MAX) {
        errno = EOVERFLOW;
        return -1L;
    }
    return (long)pos;
}

void rewind(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        return;
    }
    (void)fseeko(stream, 0, SEEK_SET);
    clearerr(stream);
}

int fgetpos(FILE* restrict stream, fpos_t* restrict pos) {
    if (pos == NULL) {
        errno = EINVAL;
        return -1;
    }
    off_t cur = ftello(stream);
    if (cur < 0) {
        return -1;
    }
    *pos = (fpos_t)cur;
    return 0;
}

int fsetpos(FILE* stream, const fpos_t* pos) {
    if (pos == NULL || *pos < 0) {
        errno = EINVAL;
        return -1;
    }
    return fseeko(stream, (off_t)*pos, SEEK_SET);
}


// ==============================================================================
// 3. ERROR HANDLING & DIAGNOSTICS
// ==============================================================================

void clearerr(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        return;
    }
    stream->flags &= ~(JFILE_EOF | JFILE_ERR);
}

int feof(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        return 0;
    }
    return (stream->flags & JFILE_EOF) != 0U;
}

int ferror(FILE* stream) {
    if (stream == NULL || !(stream->flags & JFILE_INUSE)) {
        return 0;
    }
    return (stream->flags & JFILE_ERR) != 0U;
}

void perror(const char* s) {
    int saved_errno = errno;
    if (s != NULL && s[0] != '\0') {
        (void)fputs(s, stderr);
        (void)fputs(": ", stderr);
    }
    (void)fputs(strerror(saved_errno), stderr);
    (void)fputc('\n', stderr);
}
