// File: ./jLibC/include/errno.h
// ==============================================================================
// jLibC Error Number Definitions Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Exposes the thread-ready errno accessor and standard positive
//              ISO C / POSIX error codes mapped from negative kernel SYS_ERR_*
//              return values inside src/errno/errno.c.
// ==============================================================================

#ifndef JOS_JLIBC_ERRNO_H
#define JOS_JLIBC_ERRNO_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. ERRNO STORAGE ACCESSOR
// ==============================================================================
// Exposed via a function call so backing storage can later move from a process
// global to thread-local storage (TLS) without breaking the public ABI.

// Returns a pointer to the current execution context's modifiable errno value.
int* __jlibc_errno_location(void);

// Modifiable lvalue recording the last failing library or syscall error code.
#define errno (*__jlibc_errno_location())


// ==============================================================================
// 1. STANDARD ISO C & POSIX ERROR CODES
// ==============================================================================
// All values are positive integers aligned with Linux asm-generic conventions.
// Existing values mapped from jOS SYS_ERR_* codes remain fixed.

// Operation not permitted.
#define EPERM         1

// No such file or directory (maps from SYS_ERR_NOENT).
#define ENOENT        2

// No such process.
#define ESRCH         3

// Interrupted system call or blocking wait.
#define EINTR         4

// Input/output error.
#define EIO           5

// No such device or address.
#define ENXIO         6

// Argument list too long.
#define E2BIG         7

// Executable format error.
#define ENOEXEC       8

// Bad file descriptor (maps from SYS_ERR_BADF).
#define EBADF         9

// No child processes.
#define ECHILD        10

// Resource temporarily unavailable (non-blocking operation would block).
#define EAGAIN        11

// Operation would block (alias for EAGAIN).
#define EWOULDBLOCK   EAGAIN

// Out of memory (maps from SYS_ERR_NOMEM).
#define ENOMEM        12

// Permission denied (maps from SYS_ERR_ACCESS).
#define EACCES        13

// Bad address / invalid user pointer (maps from SYS_ERR_FAULT).
#define EFAULT        14

// Device or resource busy (maps from SYS_ERR_BUSY).
#define EBUSY         16

// File already exists (maps from SYS_ERR_EXIST).
#define EEXIST        17

// No such device.
#define ENODEV        19

// Not a directory (maps from SYS_ERR_NOTDIR).
#define ENOTDIR       20

// Is a directory (maps from SYS_ERR_ISDIR).
#define EISDIR        21

// Invalid argument (maps from SYS_ERR_INVAL).
#define EINVAL        22

// Too many open files in system.
#define ENFILE        23

// Too many open files in process (maps from SYS_ERR_MFILE).
#define EMFILE        24

// Inappropriate I/O control operation (not a terminal).
#define ENOTTY        25

// File too large (maps from SYS_ERR_FBIG).
#define EFBIG         27

// No space left on device.
#define ENOSPC        28

// Illegal seek on a non-seekable descriptor.
#define ESPIPE        29

// Read-only filesystem.
#define EROFS         30

// Broken pipe.
#define EPIPE         32

// Mathematics argument out of domain of function (ISO C).
#define EDOM          33

// Result too large / out of representable range (ISO C).
#define ERANGE        34

// File name or path exceeds SYS_PATH_MAX (maps from SYS_ERR_NAMETOOLONG).
#define ENAMETOOLONG  36

// Function / system call not implemented (maps from SYS_ERR_NOSYS).
#define ENOSYS        38

// Directory not empty (maps from SYS_ERR_NOTEMPTY).
#define ENOTEMPTY     39

// Value too large to be stored in the target data type.
#define EOVERFLOW     75

// Illegal byte sequence (ISO C).
#define EILSEQ        84

// Operation not supported.
#define EOPNOTSUPP    95

// Not supported (alias for EOPNOTSUPP).
#define ENOTSUP       EOPNOTSUPP

#ifdef __cplusplus
}
#endif

#endif