// File: ./jLibC/include/fcntl.h
// ==============================================================================
// jLibC File Control Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares file-opening flags, file-descriptor control commands,
//              and POSIX open()/creat()/fcntl() entry points. Flag bit values
//              match jOS kernel SYS_O_* definitions verbatim.
// ==============================================================================

#ifndef JOS_JLIBC_FCNTL_H
#define JOS_JLIBC_FCNTL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. FILE MODE TYPE
// ==============================================================================

#ifndef JOS_MODE_T_DEFINED
#define JOS_MODE_T_DEFINED
// Unsigned 32-bit permission/type mask matching SysStat.mode in syscall_abi.h.
typedef uint32_t mode_t;
#endif


// ==============================================================================
// 1. FILE ACCESS MODES & CREATION FLAGS
// ==============================================================================
// IMPORTANT: In jOS, O_RDONLY is bit 0 (1), NOT 0 as on Linux. All bits below
// are checked against SYS_O_* with _Static_assert in src/fcntl/fcntl.c.
// Do not add unsupported O_* bits here before adding them to syscall_abi.h.

// Open for reading only (matches SYS_O_RDONLY).
#define O_RDONLY   (1 << 0)

// Open for writing only (matches SYS_O_WRONLY).
#define O_WRONLY   (1 << 1)

// Open for both reading and writing (matches SYS_O_RDWR).
#define O_RDWR     (O_RDONLY | O_WRONLY)

// Bitmask covering the file access mode flags.
#define O_ACCMODE  O_RDWR

// Create the file if it does not already exist (matches SYS_O_CREAT).
#define O_CREAT    (1 << 2)

// Truncate an existing regular file to length 0 on open (matches SYS_O_TRUNC).
#define O_TRUNC    (1 << 3)

// Position writes at the current end of file (matches SYS_O_APPEND).
#define O_APPEND   (1 << 4)

// With O_CREAT, fail with EEXIST if the file already exists (matches SYS_O_EXCL).
#define O_EXCL     (1 << 5)


// ==============================================================================
// 2. FILE DESCRIPTOR CONTROL COMMANDS (FOR fcntl)
// ==============================================================================
// F_SETFL changes O_APPEND. FD_CLOEXEC is stored for future exec support.

// Duplicate fd using the lowest available descriptor >= third argument.
#define F_DUPFD     0

// Get file descriptor flags (e.g., FD_CLOEXEC).
#define F_GETFD     1

// Set file descriptor flags.
#define F_SETFD     2

// Get file status flags and access mode.
#define F_GETFL     3

// Set modifiable file status flags.
#define F_SETFL     4

// Close-on-exec descriptor flag.
#define FD_CLOEXEC  1


// ==============================================================================
// 3. FILE OPENING & CONTROL FUNCTIONS
// ==============================================================================

// Opens the file at pathname using the specified O_* flags (optional mode_t
// argument is accepted for POSIX compatibility and currently ignored by VFS).
// Returns a non-negative file descriptor on success, or -1 with errno set.
int open(const char* pathname, int flags, ...);

// Equivalent to open(pathname, O_WRONLY | O_CREAT | O_TRUNC, mode).
// Returns a non-negative file descriptor on success, or -1 with errno set.
int creat(const char* pathname, mode_t mode);

// Performs a control operation (F_*) on an open file descriptor.
// F_DUPFD, F_SETFD and F_SETFL take an int as their third argument.
int fcntl(int fd, int cmd, ...);

#ifdef __cplusplus
}
#endif

#endif
