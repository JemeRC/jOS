// Launch every stage before waiting. Only descriptors 0..2 cross a spawn.
#include "sh.h"

static int is_builtin(const char* name) {
    for (UINT32 i = 0; sh_builtins[i]; i++)
        if (!u_strcmp(name, sh_builtins[i])) return 1;
    return 0;
}

static long launch(const Command* cmd, UINT32 flags) {
    const char* name = cmd->argv[0];
    const char* const* args = (const char* const*)cmd->argv;
    // Generic ELF headers cannot distinguish both syscall conventions.
    if (!u_strcmp(name, "linux")) {
        flags |= SYS_SPAWN_LINUX;
        name = *++args;
    }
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

// A builtin in a pipeline gets its own shell task. Its state changes
// stay local and it may block on a full pipe while the next stage runs.
static long launch_builtin(const Command* cmd, UINT32 flags) {
    const char* args[SYS_ARGC_MAX + 1U];
    args[0] = "sh";
    args[1] = "-b";
    for (int i = 0; i <= cmd->argc; i++) args[i + 2] = cmd->argv[i];
    return sys_spawn_flags("/bin/sh", args, flags);
}

static void restore(int saved[2]) {
    for (int i = 0; i < 2; i++) {
        if (saved[i] < 0) continue;
        sys_dup2(saved[i], i);
        sys_close(saved[i]);
        saved[i] = -1;
    }
}

static int redirect(int fd, int source, const char* path, int append, int saved[2]) {
    if (!*path && source < 0) return 0;
    saved[fd] = (int)sys_fcntl(fd, SYS_F_DUPFD, 3);
    if (saved[fd] < 0) return sh_error("sh", 0, saved[fd]);

    // Explicit file redirections take precedence over a pipeline endpoint.
    if (*path) {
        UINT32 mode = fd ? SYS_O_CREAT | SYS_O_WRONLY |
                           (append ? SYS_O_APPEND : SYS_O_TRUNC) : SYS_O_RDONLY;
        source = (int)sys_open(path, mode);
        if (source < 0) return sh_error("sh", path, source);
    }
    long rc = sys_dup2(source, fd);
    if (*path) sys_close(source);
    return rc < 0 ? sh_error("sh", path, rc) : 0;
}

static int validate(Command* stages, UINT32 count, int background) {
    if (background && sh_job_slots() < count) {
        u_puts("sh: job table full\n");
        return 1;
    }
    for (UINT32 i = 0; i < count; i++) {
        Command* cmd = &stages[i];
        const char* name = cmd->argv[0];
        if (!*name) return sh_error("sh", 0, SYS_ERR_INVAL);
        if (!u_strcmp(name, "linux") && (cmd->argc < 2 || !cmd->argv[1][0]))
            return sh_error("linux", 0, SYS_ERR_INVAL);
        if (!is_builtin(name)) continue;
        if (background || !u_strcmp(name, "exit") ||
            (count > 1 && ((UINT32)cmd->argc > SYS_ARGC_MAX - 2U ||
                           !u_strcmp(name, "jobs") || !u_strcmp(name, "wait") ||
                           !u_strcmp(name, "kill") || !u_strcmp(name, "history"))) ||
            ((cmd->pipe_next || *cmd->output) &&
             (!u_strcmp(name, "ps") || !u_strcmp(name, "clear")))) {
            return sh_error("sh", name, SYS_ERR_INVAL);
        }
    }
    return 0;
}

int sh_pipeline(Command* stages, UINT32 count) {
    int background = stages[count - 1U].background;
    if (validate(stages, count, background)) return 1;
    UINT32 flags = (background ? SYS_SPAWN_BACKGROUND : 0) |
                   (count > 1 ? SYS_SPAWN_PIPELINE : 0);
    int pids[SH_STAGES];
    UINT32 started = 0;
    int previous = -1;
    int status = 1;

    for (UINT32 i = 0; i < count; i++) {
        Command* cmd = &stages[i];
        int pair[2] = { -1, -1 };
        int saved[2] = { -1, -1 };
        if (cmd->pipe_next) {
            long rc = sys_pipe(pair);
            if (rc < 0) {
                sh_error("pipe", 0, rc);
                goto failed;
            }
        }

        int bad = redirect(0, previous, cmd->input, 0, saved) ||
                  redirect(1, pair[1], cmd->output, cmd->append, saved);
        if (previous >= 0) sys_close(previous);
        if (pair[1] >= 0) sys_close(pair[1]);
        previous = pair[0];
        if (bad) {
            restore(saved);
            goto failed;
        }

        int builtin = is_builtin(cmd->argv[0]);
        if (count == 1 && builtin) {
            status = sh_builtin(cmd->argc, cmd->argv);
            restore(saved);
            return status;
        }
        long pid = builtin ? launch_builtin(cmd, flags) : launch(cmd, flags);
        restore(saved);
        if (pid < 0) {
            int index = !u_strcmp(cmd->argv[0], "linux") ? 1 : 0;
            sh_error("sh", cmd->argv[index], pid);
            status = pid == SYS_ERR_NOENT ? 127 : 126;
            goto failed;
        }
        pids[started++] = (int)pid;
    }

    if (background) {
        for (UINT32 i = 0; i < count; i++) sh_add_job(pids[i], stages[i].argv[0]);
        return 0;
    }
    // The last stage determines the command status. Reap every child.
    int interrupted = 0;
    for (UINT32 i = 0; i < count; i++) {
        int code = 1;
        long waited = sys_wait(pids[i], &code);
        if (waited != pids[i]) sh_error("wait", stages[i].argv[0], waited);
        if (code == 130) interrupted = 1;
        status = code;
    }
    if (interrupted) {
        u_puts("^C\n");
        return 130;
    }
    if (status) {
        u_puts("sh: exit status ");
        sh_print_number(status);
        u_puts("\n");
    }
    return status;

failed:
    if (previous >= 0) sys_close(previous);
    for (UINT32 i = 0; i < started; i++) sys_kill(pids[i]);
    for (UINT32 i = 0; i < started; i++) sys_wait(pids[i], 0);
    return status;
}
