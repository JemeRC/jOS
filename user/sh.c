// File: ./user/sh.c
#include "jos_user.h"

#define SH_LINE_MAX 128U

static char g_line[SH_LINE_MAX];

enum { LINE_ERROR = -1, LINE_EOF, LINE_OK, LINE_OVERFLOW };

static int read_line(char* buf, UINT32 max_len) {
    static int after_cr;
    UINT32 len = 0;
    int overflow = 0;
    for (;;) {
        char ch;
        long n = sys_read(SYS_FD_STDIN, &ch, 1);
        if (n < 0) return LINE_ERROR;
        if (n == 0) return LINE_EOF;
        int skip = after_cr && ch == '\n';
        after_cr = ch == '\r';
        if (skip) continue;
        if (ch == '\r' || ch == '\n') {
            if (u_puts("\n") < 0) return LINE_ERROR;
            buf[len] = '\0';
            return overflow ? LINE_OVERFLOW : LINE_OK;
        }
        // Drain the entire line instead of executing a truncated command.
        if (overflow) continue;
        if (ch == '\b' || ch == 0x7F) {
            if (len) {
                len--;
                if (u_puts("\b \b") < 0) return LINE_ERROR;
            }
        } else if ((ch >= 0x20 && ch <= 0x7E) || ch == '\t') {
            if (len == max_len - 1U) {
                overflow = 1;
                continue;
            }
            if (ch == '\t') ch = ' ';
            buf[len++] = ch;
            if (u_write_all(SYS_FD_STDOUT, &ch, 1) < 0) return LINE_ERROR;
        }
    }
}

static int split_args(char* line, char** argv, int max_args) {
    int argc = 0;
    char* p = line;

    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        if (argc >= max_args) return -1;

        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') p++;
        if (*p != '\0') {
            *p = '\0';
            p++;
        }
    }
    return argc;
}

static void build_bin_path(const char* cmd, char* out, UINT32 max_len) {
    if (cmd[0] == '/') {
        UINT32 i = 0U;
        while (cmd[i] != '\0' && i < (max_len - 1U)) {
            out[i] = cmd[i];
            i++;
        }
        out[i] = '\0';
        return;
    }

    const char prefix[] = "/bin/";
    UINT32 i = 0U;
    while (prefix[i] != '\0' && i < (max_len - 1U)) {
        out[i] = prefix[i];
        i++;
    }
    UINT32 j = 0U;
    while (cmd[j] != '\0' && i < (max_len - 1U)) {
        out[i++] = cmd[j++];
    }
    out[i] = '\0';
}

static void print_status(long status) {
    if (status < 0) u_puts("-");
    u_put_u64(status < 0 ? 0ULL - (UINT64)status : (UINT64)status);
    u_puts("\n");
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    u_puts("\njOS user shell (/bin/sh) - type 'help' for commands.\n");

    char* args[SYS_ARGC_MAX + 1U];
    char  path[SYS_PATH_MAX];

    while (1) {
        if (u_puts("jOS> ") < 0) return 1;
        int result = read_line(g_line, sizeof(g_line));
        if (result == LINE_EOF) return 0;
        if (result == LINE_ERROR) {
            u_puts("sh: console I/O failed\n");
            return 1;
        }
        if (result == LINE_OVERFLOW) {
            u_puts("sh: line too long\n");
            continue;
        }

        int n = split_args(g_line, args, (int)SYS_ARGC_MAX);
        if (n < 0) {
            u_puts("sh: too many arguments\n");
            continue;
        }
        if (n == 0) continue;
        args[n] = 0;

        if (u_strcmp(args[0], "exit") == 0) {
            return 0;
        }
        if (u_strcmp(args[0], "help") == 0) {
            u_puts("builtins: help, pid, exit\n");
            u_puts("programs: /bin/hello, /bin/echo, /bin/ls, /bin/cat\n");
            continue;
        }
        if (u_strcmp(args[0], "pid") == 0) {
            u_put_u64((UINT64)sys_getpid());
            u_puts("\n");
            continue;
        }

        build_bin_path(args[0], path, sizeof(path));
        long child = sys_spawn(path, (const char* const*)args);
        if (child < 0L) {
            if (child == SYS_ERR_NOENT) u_puts("sh: command not found: ");
            else if (child == SYS_ERR_NOMEM) u_puts("sh: out of memory: ");
            else if (child == SYS_ERR_BUSY) u_puts("sh: cannot create task: ");
            else u_puts("sh: cannot execute: ");
            u_puts(args[0]);
            u_puts(", error ");
            print_status(child);
            continue;
        }

        int code = 0;
        long waited = sys_wait((int)child, &code);
        if (waited != child) {
            u_puts("sh: wait failed, result ");
            print_status(waited);
        } else if (code != 0) {
            u_puts("sh: exit status ");
            print_status(code);
        }
    }
}
