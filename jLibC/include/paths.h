// File: ./jLibC/include/paths.h
// ==============================================================================
// jLibC Default System Paths Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines conventional Unix/BSD filesystem path macros for shell
//              lookup, console/device nodes, and temporary storage.
// ==============================================================================

#ifndef JOS_JLIBC_PATHS_H
#define JOS_JLIBC_PATHS_H

// ==============================================================================
// 0. EXECUTABLE SEARCH PATHS & SHELL
// ==============================================================================

#define _PATH_DEFPATH   "/bin:/usr/bin"
#define _PATH_STDPATH   "/bin:/sbin:/usr/bin:/usr/sbin"
#define _PATH_BSHELL    "/bin/sh"
#define _PATH_CSHELL    "/bin/csh"
#define _PATH_SHELLS    "/etc/shells"


// ==============================================================================
// 1. DEVICE & TEMPORARY DIRECTORIES
// ==============================================================================

#define _PATH_DEV       "/dev/"
#define _PATH_CONSOLE   "/dev/console"
#define _PATH_DEVNULL   "/dev/null"
#define _PATH_DEVZERO   "/dev/zero"
#define _PATH_TTY       "/dev/tty"
#define _PATH_TMP       "/tmp/"
#define _PATH_VARRUN    "/var/run/"
#define _PATH_VARTMP    "/var/tmp/"

#endif