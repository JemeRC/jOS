// File: ./jLibC/include/sys/wait.h
// ==============================================================================
// jLibC Process Wait Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares wait(), waitpid(), option flags, and POSIX status
//              decoding macros over the jOS SYS_WAIT ABI.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_WAIT_H
#define JOS_JLIBC_SYS_WAIT_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. WAIT OPTIONS
// ==============================================================================

#define WNOHANG    1
#define WUNTRACED  2
#define WSTOPPED   WUNTRACED
#define WCONTINUED 8


// ==============================================================================
// 1. STATUS ENCODING & DECODING MACROS
// ==============================================================================

// Encodes a normal exit code or stop signal into POSIX wait-status layout.
#define W_EXITCODE(ret, sig) \
    ((int)((((unsigned int)(ret) & 0xFFU) << 8) | ((unsigned int)(sig) & 0x7FU)))
#define W_STOPCODE(sig) \
    ((int)((((unsigned int)(sig) & 0xFFU) << 8) | 0x7FU))

// True if the child terminated normally.
#define WIFEXITED(status)    (((status) & 0x7F) == 0)

// Exit status (low 8 bits) when WIFEXITED(status) is true.
#define WEXITSTATUS(status)  ((int)(((unsigned int)(status) >> 8) & 0xFFU))

// True if the child was terminated by a signal.
#define WIFSIGNALED(status)  ((((status) & 0x7F) > 0) && (((status) & 0x7F) < 0x7F))

// Terminating signal number when WIFSIGNALED(status) is true.
#define WTERMSIG(status)     ((status) & 0x7F)

// True if the child is currently stopped by a signal.
#define WIFSTOPPED(status)   (((status) & 0xFF) == 0x7F)

// Stopping signal number when WIFSTOPPED(status) is true.
#define WSTOPSIG(status)     WEXITSTATUS(status)

// True if the child was resumed by SIGCONT.
#define WIFCONTINUED(status) ((status) == 0xFFFF)

// BSD/Linux extension: true if a core dump was produced.
#define WCOREDUMP(status)    (((status) & 0x80) != 0)


// ==============================================================================
// 2. WAIT ENTRY POINTS
// ==============================================================================

// Waits for any child process. Equivalent to waitpid(-1, wstatus, 0).
pid_t wait(int* wstatus);

// Waits for the child specified by pid. Supports options == 0 or WNOHANG and
// pid > 0 or pid == -1 over the jOS SYS_WAIT syscall.
pid_t waitpid(pid_t pid, int* wstatus, int options);

#ifdef __cplusplus
}
#endif

#endif
