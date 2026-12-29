// Read standard input when no filenames are supplied or the operand is "-".
#include "jos_user.h"

static int copy_input(int fd, const char* name) {
    char buf[512];
    long n;
    while ((n = sys_read(fd, buf, sizeof(buf))) > 0) {
        if (u_write_all(SYS_FD_STDOUT, buf, (UINT64)n) < 0) return 1;
    }
    if (n >= 0) return 0;
    const char* error = "cat: error reading ";
    u_write_all(SYS_FD_STDERR, error, u_strlen(error));
    u_write_all(SYS_FD_STDERR, name, u_strlen(name));
    u_write_all(SYS_FD_STDERR, "\n", 1);
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 2) return copy_input(SYS_FD_STDIN, "stdin");
    for (int i = 1; i < argc; i++) {
        int use_stdin = !u_strcmp(argv[i], "-");
        long fd = use_stdin ? SYS_FD_STDIN : sys_open(argv[i], SYS_O_RDONLY);
        if (fd < 0) {
            const char* error = "cat: cannot open ";
            u_write_all(SYS_FD_STDERR, error, u_strlen(error));
            u_write_all(SYS_FD_STDERR, argv[i], u_strlen(argv[i]));
            u_write_all(SYS_FD_STDERR, "\n", 1);
            return 1;
        }
        int rc = copy_input((int)fd, argv[i]);
        if (!use_stdin && sys_close((int)fd) < 0) return 1;
        if (rc) return rc;
    }
    return 0;
}
