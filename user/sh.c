// User shell. Only external commands create tasks.
#include "shell/sh.h"

char sh_cwd[SYS_PATH_MAX];
char sh_oldpwd[SYS_PATH_MAX];
int sh_status;

static struct {
    int pid;
    char name[SYS_ARG_MAX];
} jobs[SH_JOBS];

int sh_copy(char* dst, UINT32 capacity, const char* src) {
    UINT32 i = 0;
    while (src[i]) {
        if (i + 1U >= capacity) return 0;
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
    return 1;
}

void sh_print_number(long value) {
    if (value < 0) u_puts("-");
    u_put_u64(value < 0 ? 0ULL - (UINT64)value : (UINT64)value);
}

int sh_error(const char* cmd, const char* path, long err) {
    u_puts(cmd);
    u_puts(": ");
    if (path) {
        u_puts(path);
        u_puts(": ");
    }
    switch (err) {
        case SYS_ERR_NOENT: u_puts("not found"); break;
        case SYS_ERR_EXIST: u_puts("already exists"); break;
        case SYS_ERR_NOTDIR: u_puts("not a directory"); break;
        case SYS_ERR_ISDIR: u_puts("is a directory"); break;
        case SYS_ERR_ACCESS: u_puts("access denied"); break;
        case SYS_ERR_BUSY: u_puts("resource busy"); break;
        case SYS_ERR_NOTEMPTY: u_puts("directory not empty"); break;
        case SYS_ERR_NAMETOOLONG: u_puts("name too long"); break;
        case SYS_ERR_NOMEM: u_puts("out of memory"); break;
        case SYS_ERR_INVAL: u_puts("invalid argument or executable"); break;
        default: u_puts("error "); sh_print_number(err);
    }
    u_puts("\n");
    return 1;
}

static void job_label(UINT32 i) {
    u_puts("[");
    sh_print_number(jobs[i].pid);
    u_puts("] ");
    u_puts(jobs[i].name);
}

static int collect(UINT32 i, int block) {
    int status;
    long result = sys_wait_flags(jobs[i].pid, &status, block ? 0 : SYS_WAIT_NOHANG);
    if (!result) return 0;
    job_label(i);
    jobs[i].pid = 0;
    if (result < 0) return sh_error("wait", 0, result);
    u_puts(" done (");
    sh_print_number(status);
    u_puts(")\n");
    return status;
}

void sh_collect_jobs(void) {
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) collect(i, 0);
    }
}

int sh_jobs(int argc, char** argv) {
    int list = !u_strcmp(argv[0], "jobs");
    int stop = !u_strcmp(argv[0], "kill");
    if (list) sh_collect_jobs();
    if (argc > 2 || (stop && argc != 2) || (list && argc != 1))
        return sh_error(argv[0], 0, SYS_ERR_INVAL);
    long pid = 0;
    if (argc == 2) {
        for (const char* p = argv[1]; *p; p++) {
            if (*p < '0' || *p > '9' || (pid = pid * 10 + *p - '0') > 0x7FFFFFFFL)
                return sh_error(argv[0], argv[1], SYS_ERR_INVAL);
        }
        if (!pid) return sh_error(argv[0], argv[1], SYS_ERR_INVAL);
    }
    int result = 0;
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (!jobs[i].pid || (pid && pid != jobs[i].pid)) continue;
        if (list) {
            job_label(i);
            u_puts(" running\n");
        } else {
            if (stop) {
                long rc = sys_kill(jobs[i].pid);
                if (rc < 0 && rc != SYS_ERR_NOENT) return sh_error("kill", argv[1], rc);
            }
            result = collect(i, 1);
            if (pid) return stop ? 0 : result;
        }
    }
    return pid ? sh_error(argv[0], argv[1], SYS_ERR_NOENT) : result;
}

static long launch(const Command* cmd) {
    const char* name = cmd->argv[0];
    const char* const* args = (const char* const*)cmd->argv;
    UINT32 flags = cmd->background ? SYS_SPAWN_BACKGROUND : 0;
    for (const char* p = name; *p; p++) {
        if (*p == '/') return sys_spawn_flags(name, args, flags);
    }

    const char* search = sh_var("PATH");
    char path[SYS_PATH_MAX];
    while (sh_path_dir(&search, path)) {
        UINT32 len = (UINT32)u_strlen(path);
        if (path[len - 1] != '/') path[len++] = '/';
        if (!sh_copy(path + len, sizeof(path) - len, name)) return SYS_ERR_NAMETOOLONG;
        long pid = sys_spawn_flags(path, args, flags);
        if (pid != SYS_ERR_NOENT && pid != SYS_ERR_NOTDIR) return pid;
    }
    return SYS_ERR_NOENT;
}

static int execute(Command* cmd) {
    const char* name = cmd->argv[0];
    if (!*name) return sh_error("sh", 0, SYS_ERR_INVAL);
    for (UINT32 i = 0; sh_builtins[i]; i++) {
        if (u_strcmp(name, sh_builtins[i])) continue;
        if (cmd->background) {
            u_puts("sh: builtins cannot run in the background\n");
            return 1;
        }
        return sh_builtin(cmd->argc, cmd->argv);
    }

    UINT32 slot = 0;
    if (cmd->background) {
        while (slot < SH_JOBS && jobs[slot].pid) slot++;
        if (slot == SH_JOBS) {
            u_puts("sh: job table full\n");
            return 1;
        }
    }
    long pid = launch(cmd);
    if (pid < 0) {
        sh_error("sh", name, pid);
        return pid == SYS_ERR_NOENT ? 127 : 126;
    }
    if (cmd->background) {
        jobs[slot].pid = (int)pid;
        sh_copy(jobs[slot].name, sizeof(jobs[slot].name), name);
        job_label(slot);
        u_puts("\n");
        return 0;
    }
    int status;
    long waited = sys_wait((int)pid, &status);
    if (waited != pid) return sh_error("wait", name, waited);
    if (status == 130) u_puts("^C\n");
    else if (status) {
        u_puts("sh: exit status ");
        sh_print_number(status);
        u_puts("\n");
    }
    return status;
}

int main(int argc, char** argv) {
    int batch = argc == 3 && !u_strcmp(argv[1], "-c");
    if (argc > 1 && !batch) {
        u_puts("usage: sh [-c command]\n");
        return 2;
    }
    static char line[SH_LINE_MAX];
    static Command cmd;
    if (sys_getcwd(sh_cwd, sizeof(sh_cwd)) < 0) return 1;
    sh_env_refresh();
    if (!sh_var("HOME")) sys_env_set("HOME", "/");
    if (!sh_var("PATH")) sys_env_set("PATH", "/bin");
    if (!sh_var("USER")) sys_env_set("USER", "jos");
    sh_env_refresh();
    if (!batch) u_puts("\njOS user shell (/bin/sh) - type 'help' for commands.\n");
    for (;;) {
        sh_collect_jobs();
        int result = batch ? LINE_OK : sh_read_line(line);
        if (result == LINE_EOF) break;
        if (result == LINE_ERROR) {
            u_puts("sh: console I/O failed\n");
            return 1;
        }
        if (result == LINE_OVERFLOW) {
            u_puts("sh: line too long\n");
            sh_status = 2;
            continue;
        }
        if (result == LINE_CANCEL) {
            sh_status = 130;
            continue;
        }
        const char* next = batch ? argv[2] : line;
        while (*next) {
            int n = sh_parse(&next, &cmd);
            if (n < 0) sh_status = 2;
            if (n <= 0) break;
            if (!cmd.background && !u_strcmp(cmd.argv[0], "exit") && n == 1) goto leave;
            sh_status = execute(&cmd);
            if (sh_status == 130) break;
        }
        if (batch) break;
    }
leave:
    // A shell session owns its jobs. Avoid output racing the recovery console.
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) sys_kill(jobs[i].pid);
    }
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) collect(i, 1);
    }
    return batch ? sh_status : 0;
}
