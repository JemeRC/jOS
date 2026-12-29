// File: ./user/cat.c
#include "jos_user.h"

static char g_buf[256];

int main(int argc, char** argv) {
    if (argc < 2) {
        u_puts("usage: cat <file>\n");
        return 1;
    }

    for (int i = 1; i < argc; i++) {
        long fd = sys_open(argv[i], SYS_O_RDONLY);
        if (fd < 0L) {
            u_puts("cat: cannot open ");
            u_puts(argv[i]);
            u_puts("\n");
            return 1;
        }

        long n;
        while ((n = sys_read((int)fd, g_buf, sizeof(g_buf))) > 0L) {
            if (u_write_all(SYS_FD_STDOUT, g_buf, (UINT64)n) < 0) {
                sys_close((int)fd);
                u_puts("cat: write failed\n");
                return 1;
            }
        }
        if (sys_close((int)fd) < 0 || n < 0) {
            u_puts("cat: error reading ");
            u_puts(argv[i]);
            u_puts("\n");
            return 1;
        }
    }
    return 0;
}
