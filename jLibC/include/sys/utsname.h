// File: ./jLibC/include/sys/utsname.h
// ==============================================================================
// jLibC System Identification Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares struct utsname and uname() reporting static jOS identity
//              and compile-time architecture without requiring a syscall.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_UTSNAME_H
#define JOS_JLIBC_SYS_UTSNAME_H

#ifdef __cplusplus
extern "C" {
#endif

#define _JLIBC_UTSNAME_LEN 65

struct utsname {
    char sysname[_JLIBC_UTSNAME_LEN];
    char nodename[_JLIBC_UTSNAME_LEN];
    char release[_JLIBC_UTSNAME_LEN];
    char version[_JLIBC_UTSNAME_LEN];
    char machine[_JLIBC_UTSNAME_LEN];
};

// Populates *out with OS identity fields. Returns 0, or -1 (EFAULT) if NULL.
int uname(struct utsname* out);

#ifdef __cplusplus
}
#endif

#endif