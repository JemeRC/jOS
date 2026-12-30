#ifndef JOS_LINUX_SYSCALL_H
#define JOS_LINUX_SYSCALL_H

#include <syscall_abi.h>

// Only operations with up to three arguments are currently exposed.
long linux_dispatch(UINT64 nr, UINT64 a, UINT64 b, UINT64 c);
// Uses the same checked user-memory path as native applications.
long syscall_user_operation(UINT64 op, UINT64 a, UINT64 b, UINT64 c);

#endif
