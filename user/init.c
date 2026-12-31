// PID 1 owns the interactive session. Boot retains jShell for recovery.
#include "jos_user.h"

int main(void) {
    if (sys_getpid() != 1 || sys_getppid() != 0) {
        u_puts("init: only the kernel can start PID 1\n");
        return 1;
    }

    SysStat st;
    if (sys_stat("/home", &st) == 0 && st.type == SYS_NODE_DIR)
        sys_env_set("HOME", "/home");

    const char* argv[] = { "/bin/sh", 0 };
    long pid = sys_spawn(argv[0],argv);
    if (pid < 2) {
        u_puts("init: cannot start /bin/sh\n");
        return 1;
    }

    int status;
    if (sys_wait((int)pid,&status) != pid) {
        u_puts("init: could not collect shell status\n");
        return 1;
    }
    if (status == 0) u_puts("/bin/sh exited (status 0)\n");
    else u_puts("init: shell exited with an error\n");
    return status;
}
