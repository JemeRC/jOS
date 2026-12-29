// File: ./jLibC/src/stdio/stdio_internal.h
// ==============================================================================
// jLibC Internal Buffered Stream Layout & Helpers
// Target:      jLibC internal (not installed as a public user header)
// Description: Defines the concrete struct _JLIBC_FILE layout, stream state
//              flags, static stream pool, and shared internal I/O helpers used
//              across file.c, io.c, printf.c, and scanf.c.
// ==============================================================================

#ifndef JLIBC_INTERNAL_STDIO_H
#define JLIBC_INTERNAL_STDIO_H

#include <stdio.h>

// ==============================================================================
// 0. STREAM STATE & CAPABILITY FLAGS
// ==============================================================================

#define JFILE_INUSE    (1U << 0)   // Slot in g_jfiles[] is allocated.
#define JFILE_READ     (1U << 1)   // Stream allows read operations.
#define JFILE_WRITE    (1U << 2)   // Stream allows write operations.
#define JFILE_APPEND   (1U << 3)   // Stream was opened in append mode.
#define JFILE_EOF      (1U << 4)   // End-of-file indicator is set.
#define JFILE_ERR      (1U << 5)   // Error indicator is set.
#define JFILE_DIRTY    (1U << 6)   // Buffer holds unsent output bytes.
#define JFILE_READING  (1U << 7)   // Buffer holds unread input bytes.
#define JFILE_STATIC   (1U << 8)   // Reserved slot for stdin/stdout/stderr.
#define JFILE_STARTED  (1U << 9)   // At least one I/O call has occurred.
#define JFILE_USERBUF  (1U << 10)  // Caller supplied buf via setvbuf/setbuf.


// ==============================================================================
// 1. CONCRETE FILE STREAM STRUCTURE
// ==============================================================================

struct _JLIBC_FILE {
    int            fd;
    unsigned int   flags;
    int            bufmode;
    unsigned char* buf;
    size_t         buf_cap;
    size_t         rpos;
    size_t         rlen;
    size_t         wlen;
    int            has_unget;
    unsigned char  unget_ch;
    int            is_tmp;
    char           tmp_path[L_tmpnam];
};


// ==============================================================================
// 2. SHARED STREAM POOL & INTERNAL PRIMITIVES
// ==============================================================================

extern FILE          __jlibc_files[FOPEN_MAX];
extern unsigned char __jlibc_file_bufs[FOPEN_MAX][BUFSIZ];

// Writes all len bytes to fd, looping across partial writes. Returns 0 or -1.
int __jlibc_write_all(int fd, const unsigned char* data, size_t len);

// Flushes pending buffered output on stream. Returns 0 on success, EOF on error.
int __jlibc_flush_out(FILE* stream);

// Discards buffered input bytes (rewinding underlying fd offset if seekable).
void __jlibc_drop_read_buf(FILE* stream);

// Parses ISO C mode string ("r", "w", "a", "+", "b", "x"). Returns 0 or -1.
int __jlibc_parse_mode(const char* mode, int* out_oflags,
                       unsigned int* out_jflags);

// Initializes a FILE slot with descriptor, flags, and buffer configuration.
void __jlibc_init_stream(FILE* stream, size_t slot_idx, int fd,
                         unsigned int jflags, int bufmode, int keep_static);

// Releases a non-static slot back to the pool (static slots remain usable).
void __jlibc_release_stream(FILE* stream);

// Flushes, closes, and unlinks any open temporary streams (called by exit()).
void __jlibc_close_tmpfiles(void);

// Allocates a free slot from __jlibc_files[] and sets *out_idx. Returns NULL if full.
FILE* __jlibc_alloc_stream(size_t* out_idx);


#endif