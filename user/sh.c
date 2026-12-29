// File: ./user/sh.c
#include "jos_user.h"

#define SH_LINE_MAX 128U

static char g_line[SH_LINE_MAX];

static UINT32 read_line(char* buf, UINT32 max_len) {
    UINT32 len = 0U;
    while (1) {
        char ch = '\0';
        long n = sys_read(SYS_FD_STDIN, &ch, 1ULL);
        if (n <= 0L) {
            sys_yield();
            continue;
        }

        if (ch == '\r' || ch == '\n') {
            u_puts("\n");
            buf[len] = '\0';
            return len;
        }

        if (ch == '\b' || ch == 0x7F) {
            if (len > 0U) {
                len--;
                u_puts("\b \b");
            }
            continue;
        }

        if (ch >= 0x20 && ch <= 0x7E && len < (max_len - 1U)) {
            buf[len++] = ch;
            sys_write(SYS_FD_STDOUT, &ch, 1ULL);
        }
    }
}

static int split_args(char* line, char** argv, int max_args) {
    int argc = 0;
    char* p = line;

    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        if (argc >= max_args) break;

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

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    u_puts("\njOS user shell (/bin/sh) - type 'help' for commands.\n");

    char* args[SYS_ARGC_MAX + 1U];
    char  path[SYS_PATH_MAX];

    while (1) {
        u_puts("jOS> ");
        read_line(g_line, sizeof(g_line));

        int n = split_args(g_line, args, (int)SYS_ARGC_MAX);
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
            u_puts("sh: command not found: ");
            u_puts(args[0]);
            u_puts("\n");
            continue;
        }

        int code = 0;
        sys_wait((int)child, &code);
    }
}