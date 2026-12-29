// File: ./user/ls.c
#include "jos_user.h"

int main(int argc, char** argv) {
    const char* path = (argc > 1 && argv[1][0] != '\0') ? argv[1] : "/";

    long fd = sys_open(path, SYS_O_RDONLY);
    if (fd < 0L) {
        u_puts("ls: cannot open ");
        u_puts(path);
        u_puts("\n");
        return 1;
    }

    SysDirent ent;
    long rc;
    while ((rc = sys_readdir((int)fd, &ent)) > 0) {
        if (u_puts(ent.name) < 0) break;
        if (ent.type == SYS_NODE_DIR) {
            if (u_puts("/\n") < 0) break;
        } else if (u_puts("  (") < 0 || u_put_u64(ent.size) < 0 ||
                   u_puts(" B)\n") < 0) break;
    }
    if (sys_close((int)fd) < 0 || rc != 0) {
        u_puts(rc > 0 ? "ls: output failed\n" : "ls: cannot read directory\n");
        return 1;
    }
    return 0;
}
