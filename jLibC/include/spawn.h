// File: ./jLibC/include/spawn.h
// ==============================================================================
// jLibC POSIX Spawn Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares posix_spawn(), posix_spawnp(), spawn attributes, and
//              file-action helpers over the jOS SYS_SPAWN ABI.
//              Signal/scheduler attribute APIs are omitted until <signal.h>
//              and <sched.h> exist.
// ==============================================================================

#ifndef JOS_JLIBC_SPAWN_H
#define JOS_JLIBC_SPAWN_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
    #define _JLIBC_RESTRICT
#else
    #define _JLIBC_RESTRICT restrict
#endif

// ==============================================================================
// 0. SPAWN ATTRIBUTE FLAGS
// ==============================================================================

#define POSIX_SPAWN_RESETIDS      0x01
#define POSIX_SPAWN_SETPGROUP     0x02
#define POSIX_SPAWN_SETSIGDEF     0x04
#define POSIX_SPAWN_SETSIGMASK    0x08
#define POSIX_SPAWN_SETSCHEDPARAM 0x10
#define POSIX_SPAWN_SETSCHEDULER  0x20
#define POSIX_SPAWN_USEVFORK      0x40
#define POSIX_SPAWN_SETSID        0x80


// ==============================================================================
// 1. OPAQUE TYPES
// ==============================================================================

typedef struct {
    short __flags;
    pid_t __pgrp;
} posix_spawnattr_t;

struct _jlibc_spawn_action;

typedef struct {
    struct _jlibc_spawn_action* __head;
    struct _jlibc_spawn_action* __tail;
} posix_spawn_file_actions_t;


// ==============================================================================
// 2. SPAWN ATTRIBUTES
// ==============================================================================

int posix_spawnattr_init(posix_spawnattr_t* attr);
int posix_spawnattr_destroy(posix_spawnattr_t* attr);

int posix_spawnattr_getflags(const posix_spawnattr_t* _JLIBC_RESTRICT attr,
                             short* _JLIBC_RESTRICT flags);
int posix_spawnattr_setflags(posix_spawnattr_t* attr, short flags);

int posix_spawnattr_getpgroup(const posix_spawnattr_t* _JLIBC_RESTRICT attr,
                              pid_t* _JLIBC_RESTRICT pgroup);
int posix_spawnattr_setpgroup(posix_spawnattr_t* attr, pid_t pgroup);


// ==============================================================================
// 3. FILE ACTIONS
// ==============================================================================

int posix_spawn_file_actions_init(posix_spawn_file_actions_t* file_actions);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t* file_actions);

int posix_spawn_file_actions_addopen(
    posix_spawn_file_actions_t* _JLIBC_RESTRICT file_actions,
    int fd,
    const char* _JLIBC_RESTRICT path,
    int oflag,
    mode_t mode);

int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t* file_actions,
                                      int fd);

int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t* file_actions,
                                     int fd,
                                     int newfd);


// ==============================================================================
// 4. SPAWN ENTRY POINTS
// ==============================================================================

// All posix_spawn* functions return 0 on success or a positive error number
// directly (they do not return -1).
// Pass NULL for envp to inherit. Explicit environments require a future ABI.
int posix_spawn(pid_t* _JLIBC_RESTRICT pid,
                const char* _JLIBC_RESTRICT path,
                const posix_spawn_file_actions_t* file_actions,
                const posix_spawnattr_t* _JLIBC_RESTRICT attrp,
                char* const argv[_JLIBC_RESTRICT],
                char* const envp[_JLIBC_RESTRICT]);

int posix_spawnp(pid_t* _JLIBC_RESTRICT pid,
                 const char* _JLIBC_RESTRICT file,
                 const posix_spawn_file_actions_t* file_actions,
                 const posix_spawnattr_t* _JLIBC_RESTRICT attrp,
                 char* const argv[_JLIBC_RESTRICT],
                 char* const envp[_JLIBC_RESTRICT]);

#undef _JLIBC_RESTRICT

#ifdef __cplusplus
}
#endif

#endif
