// File: ./jLibC/include/unistd.h
// ==============================================================================
// jLibC POSIX System Services Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares standard POSIX file descriptors, seek/access constants,
//              I/O wrappers, process lifecycle calls, and sleep helpers.
//              Comments identify which calls already map to jOS syscall_abi.h
//              and which await future kernel syscalls (returning ENOSYS).
// ==============================================================================

#ifndef JOS_JLIBC_UNISTD_H
#define JOS_JLIBC_UNISTD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. STANDARD TYPES, ATTRIBUTES & DESCRIPTOR CONSTANTS
// ==============================================================================

#ifndef JOS_JLIBC_NORETURN
#if defined(__cplusplus)
    #define JOS_JLIBC_NORETURN [[noreturn]]
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
    #define JOS_JLIBC_NORETURN [[noreturn]]
#else
    #define JOS_JLIBC_NORETURN _Noreturn
#endif
#endif

#ifndef JOS_SSIZE_T_DEFINED
#define JOS_SSIZE_T_DEFINED
// Signed byte count capable of returning -1 on error.
typedef int64_t ssize_t;
#endif

#ifndef JOS_OFF_T_DEFINED
#define JOS_OFF_T_DEFINED
// Signed 64-bit file offset matching jOS VFS sizes.
typedef int64_t off_t;
#endif

#ifndef JOS_PID_T_DEFINED
#define JOS_PID_T_DEFINED
// Process / task identifier matching jOS Task.id.
typedef int pid_t;
#endif

#ifndef JOS_UID_T_DEFINED
#define JOS_UID_T_DEFINED
// User identifier placeholder (single-user kernel model for now).
typedef uint32_t uid_t;
#endif

#ifndef JOS_GID_T_DEFINED
#define JOS_GID_T_DEFINED
// Group identifier placeholder (single-user kernel model for now).
typedef uint32_t gid_t;
#endif

// Standard pre-opened file descriptors (verified against SYS_FD_* in unistd.c).
#define STDIN_FILENO   0
#define STDOUT_FILENO  1
#define STDERR_FILENO  2

// Seek origin constants (verified against SYS_SEEK_* in unistd.c).
#ifndef SEEK_SET
#define SEEK_SET       0
#endif
#ifndef SEEK_CUR
#define SEEK_CUR       1
#endif
#ifndef SEEK_END
#define SEEK_END       2
#endif

// Bitmask flags for access().
#define F_OK           0  // Test for existence.
#define X_OK           1  // Test for execute permission.
#define W_OK           2  // Test for write permission.
#define R_OK           4  // Test for read permission.


// ==============================================================================
// 1. FILE DESCRIPTOR & FILESYSTEM I/O
// ==============================================================================

// Reads up to count bytes from fd into buf (backed by SYS_READ).
// Returns bytes read (0 on EOF), or -1 with errno set.
ssize_t read(int fd, void* buf, size_t count);

// Writes up to count bytes from buf to fd (backed by SYS_WRITE).
// Returns bytes written, or -1 with errno set.
ssize_t write(int fd, const void* buf, size_t count);

// Closes open descriptor fd (backed by SYS_CLOSE). Returns 0 or -1 on error.
int close(int fd);

// Repositions the offset of fd (backed by SYS_SEEK).
// Returns the new offset from start of file, or -1 with errno set.
off_t lseek(int fd, off_t offset, int whence);

// Removes a file entry from VFS (backed by SYS_UNLINK). Returns 0 or -1.
int unlink(const char* pathname);

// Removes an empty directory (can be backed by SYS_UNLINK in jOS VFS).
int rmdir(const char* pathname);

// Resizes the file at path to length bytes.
// Note: awaits kernel SYS_TRUNCATE; returns -1 with errno = ENOSYS until wired.
int truncate(const char* path, off_t length);

// Resizes the open file descriptor fd to length bytes.
// Note: awaits kernel SYS_FTRUNCATE; returns -1 with errno = ENOSYS until wired.
int ftruncate(int fd, off_t length);

// Flushes modified data/metadata for fd to backing storage.
// Note: awaits persistent block storage; currently returns 0 on tmpfs or ENOSYS.
int fsync(int fd);

// Duplicates oldfd onto the lowest free descriptor slot.
// Note: awaits kernel SYS_DUP; returns -1 with errno = ENOSYS until wired.
int dup(int oldfd);

// Duplicates oldfd onto descriptor number newfd (closing newfd if open).
// Note: awaits kernel SYS_DUP2; returns -1 with errno = ENOSYS until wired.
int dup2(int oldfd, int newfd);

// Creates a unidirectional pipe: pipefd[0] for reading, pipefd[1] for writing.
// Note: awaits kernel SYS_PIPE; returns -1 with errno = ENOSYS until wired.
int pipe(int pipefd[2]);

// Returns 1 if fd refers to an interactive console/terminal, else 0 with errno.
int isatty(int fd);

// Checks caller access permissions for pathname (mode is F_OK or R/W/X_OK mask).
int access(const char* pathname, int mode);


// ==============================================================================
// 2. WORKING DIRECTORY
// ==============================================================================

// Copies the current working directory into buf (up to size bytes).
// Note: awaits per-task cwd in kernel; currently returns "/" or ENOSYS.
char* getcwd(char* buf, size_t size);

// Changes the calling process's current working directory to path.
// Note: awaits kernel SYS_CHDIR; returns -1 with errno = ENOSYS until wired.
int chdir(const char* path);


// ==============================================================================
// 3. PROCESS IDENTITY & LIFECYCLE
// ==============================================================================

// Immediately terminates the calling process with exit code status (SYS_EXIT).
JOS_JLIBC_NORETURN void _exit(int status);

// Returns the calling process identifier (backed by SYS_GETPID).
pid_t getpid(void);

// Returns the parent process identifier.
// Note: awaits parent tracking / SYS_GETPPID in kernel.
pid_t getppid(void);

// Clones the calling process (returns 0 in child, child PID in parent, or -1).
// Note: awaits kernel SYS_FORK; jOS currently uses SYS_SPAWN for new programs.
pid_t fork(void);

// Replaces the current process image using an explicit argv array.
// Note: awaits kernel SYS_EXECVE; returns -1 with errno = ENOSYS until wired.
int execv(const char* path, char* const argv[]);

// Replaces the current process image with explicit argv and envp arrays.
// Note: awaits kernel SYS_EXECVE; returns -1 with errno = ENOSYS until wired.
int execve(const char* pathname, char* const argv[], char* const envp[]);

// Searches PATH for file and replaces the current process image.
// Note: awaits kernel SYS_EXECVE and environment support.
int execvp(const char* file, char* const argv[]);


// ==============================================================================
// 4. SLEEP & PROGRAM BREAK
// ==============================================================================

// Suspends execution for seconds (backed by SYS_SLEEP_MS). Returns 0.
unsigned int sleep(unsigned int seconds);

// Suspends execution for at least usec microseconds (rounded up to milliseconds
// on jOS SYS_SLEEP_MS). Returns 0 on success.
int usleep(unsigned int usec);

// Adjusts the end of the process data segment by increment bytes.
// Returns previous break address, or (void*)-1 with errno set.
// Note: awaits kernel SYS_BRK / VMA growth.
void* sbrk(intptr_t increment);

// Sets the end of the process data segment to addr. Returns 0 or -1.
// Note: awaits kernel SYS_BRK / VMA growth.
int brk(void* addr);

#ifdef __cplusplus
}
#endif

#endif