// File: ./user/cat.c
// Read standard input when no filenames are supplied or the operand is "-".
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>

static int write_all(int fd, const char* buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

static void report_error(const char* prefix, const char* name) {
    (void)write_all(STDERR_FILENO, prefix, strlen(prefix));
    (void)write_all(STDERR_FILENO, name, strlen(name));
    (void)write_all(STDERR_FILENO, "\n", 1);
}

static int copy_input(int fd, const char* name) {
    char buf[512];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            if (write_all(STDOUT_FILENO, buf, (size_t)n) < 0) return 1;
            continue;
        }
        if (n == 0) return 0;
        if (errno == EINTR) continue;
        report_error("cat: error reading ", name);
        return 1;
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return copy_input(STDIN_FILENO, "stdin");

    for (int i = 1; i < argc; i++) {
        int use_stdin = (strcmp(argv[i], "-") == 0);
        int fd;
        if (use_stdin) {
            fd = STDIN_FILENO;
        } else {
            do {
                fd = open(argv[i], O_RDONLY);
            } while (fd < 0 && errno == EINTR);
        }
        if (fd < 0) {
            report_error("cat: cannot open ", argv[i]);
            return 1;
        }

        int rc = copy_input(fd, argv[i]);
        if (!use_stdin && close(fd) < 0) return 1;
        if (rc != 0) return rc;
    }
    return 0;
}