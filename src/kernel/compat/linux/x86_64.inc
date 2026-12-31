// Linux arch/x86/entry/syscalls/syscall_64.tbl (LP64 only)
[0] = SYS_READ + 1,
[1] = SYS_WRITE + 1,
[2] = SYS_OPEN + 1, // open
[3] = SYS_CLOSE + 1,
[8] = SYS_SEEK + 1,
[12] = SYS_BRK + 1,
[22] = SYS_PIPE + 1,
[24] = SYS_YIELD + 1,
[32] = SYS_FCNTL + 1, // dup
[39] = SYS_GETPID + 1,
[60] = SYS_EXIT + 1,
[79] = SYS_GETCWD + 1,
[80] = SYS_CHDIR + 1,
[110] = SYS_GETPPID + 1,
[231] = SYS_EXIT + 1,
[257] = SYS_OPEN + 1, // openat
