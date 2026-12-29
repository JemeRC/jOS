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
    while (sys_readdir((int)fd, &ent) > 0L) {
        u_puts(ent.name);
        if (ent.type == SYS_NODE_DIR) {
            u_puts("/");
        } else {
            u_puts("  (");
            u_put_u64(ent.size);
            u_puts(" B)");
        }
        u_puts("\n");
    }

    sys_close((int)fd);
    return 0;
}