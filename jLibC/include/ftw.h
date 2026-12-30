// File: ./jLibC/include/ftw.h
// ==============================================================================
// jLibC File Tree Walk Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ftw(), nftw(), struct FTW, and POSIX FTW_* constants.
// ==============================================================================

#ifndef JOS_JLIBC_FTW_H
#define JOS_JLIBC_FTW_H

#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. CALLBACK TYPE FLAGS
// ==============================================================================

#define FTW_F     0   // Non-directory file.
#define FTW_D     1   // Directory (pre-order).
#define FTW_DNR   2   // Directory that could not be opened/read.
#define FTW_DP    3   // Directory (post-order, when FTW_DEPTH is set).
#define FTW_NS    4   // stat() failed on the entry.
#define FTW_SL    5   // Symbolic link.
#define FTW_SLN   6   // Symbolic link pointing to a nonexistent file.


// ==============================================================================
// 1. NFTW TRAVERSAL FLAGS
// ==============================================================================

#define FTW_PHYS  0x01  // Physical walk (do not follow symlinks).
#define FTW_MOUNT 0x02  // Stay on the starting filesystem (st_dev).
#define FTW_CHDIR 0x04  // Change cwd into each directory while scanning it.
#define FTW_DEPTH 0x08  // Visit directories after their contents (post-order).


// ==============================================================================
// 2. TYPES & ENTRY POINTS
// ==============================================================================

struct FTW {
    int base;   // Offset of the filename component within fpath.
    int level;  // Depth relative to the starting path (root is 0).
};

int ftw(const char* path,
        int (*fn)(const char* fpath, const struct stat* sb, int typeflag),
        int fd_limit);

int nftw(const char* path,
         int (*fn)(const char* fpath, const struct stat* sb, int typeflag,
                   struct FTW* ftwbuf),
         int fd_limit,
         int flags);

#ifdef __cplusplus
}
#endif

#endif