// File: ./user/shell/pipeline.c
// Launch every stage before waiting. Only descriptors 0..2 cross a spawn.
#include "sh.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int is_builtin(const char* name) {
    for (size_t i = 0U; sh_builtins[i]; i++) {
        if (strcmp(name, sh_builtins[i]) == 0) return 1;
    }
    return 0;
}

static long launch(const Command* cmd, UINT32 flags) {
    const char* name = cmd->argv[0];
    const char* const* args = (const char* const*)cmd->argv;
    // Generic ELF headers cannot distinguish both syscall conventions.
    if (strcmp(name, "linux") == 0) {
        flags |= SYS_SPAWN_LINUX;
        name = *++args;
    }
    if (strchr(name, '/') != NULL) return sys_spawn_flags(name, args, flags);

    const char* search = sh_var("PATH");
    char path[SYS_PATH_MAX];
    while (sh_path_dir(&search, path)) {
        size_t len = strlen(path);
        if (len == 0U || path[len - 1U] != '/') {
            if (len + 1U >= sizeof(path)) return SYS_ERR_NAMETOOLONG;
            path[len++] = '/';
        }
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
        (void)dup2(saved[i], i);
        (void)close(saved[i]);
        saved[i] = -1;
    }
}

static int redirect(int fd, int source, const char* path, int append, int saved[2]) {
    if (!*path && source < 0) return 0;
    saved[fd] = fcntl(fd, F_DUPFD, 3);
    if (saved[fd] < 0) return sh_errno("sh", NULL, errno);

    // Explicit file redirections take precedence over a pipeline endpoint.
    if (*path) {
        int flags = fd ? (O_CREAT | O_WRONLY | (append ? O_APPEND : O_TRUNC)) : O_RDONLY;
        do {
            source = open(path, flags, 0644);
        } while (source < 0 && errno == EINTR);
        if (source < 0) return sh_errno("sh", path, errno);
    }
    int rc = dup2(source, fd);
    int err = (rc < 0) ? errno : 0;
    if (*path) (void)close(source);
    return rc < 0 ? sh_errno("sh", path, err) : 0;
}

static int validate(Command* stages, size_t count, int background) {
    if (background && sh_job_slots() < count) {
        (void)sh_puts("sh: job table full\n");
        return 1;
    }
    for (size_t i = 0U; i < count; i++) {
        Command* cmd = &stages[i];
        const char* name = cmd->argv[0];
        if (!*name) return sh_errno("sh", NULL, EINVAL);
        if (strcmp(name, "linux") == 0 && (cmd->argc < 2 || !cmd->argv[1][0]))
            return sh_errno("linux", NULL, EINVAL);
        if (!is_builtin(name)) continue;
        if (background || strcmp(name, "exit") == 0 ||
            (count > 1U && ((uint32_t)cmd->argc > SYS_ARGC_MAX - 2U ||
                            strcmp(name, "jobs") == 0 || strcmp(name, "wait") == 0 ||
                            strcmp(name, "kill") == 0 || strcmp(name, "history") == 0)) ||
            ((cmd->pipe_next || *cmd->output) &&
             (strcmp(name, "ps") == 0 || strcmp(name, "clear") == 0))) {
            return sh_errno("sh", name, EINVAL);
        }
    }
    return 0;
}

int sh_pipeline(Command* stages, size_t count) {
    int background = stages[count - 1U].background;
    if (validate(stages, count, background)) return 1;
    UINT32 flags = (background ? SYS_SPAWN_BACKGROUND : 0U) |
                   (count > 1U ? SYS_SPAWN_PIPELINE : 0U);
    int pids[SH_STAGES];
    size_t started = 0U;
    int previous = -1;
    int status = 1;

    for (size_t i = 0U; i < count; i++) {
        Command* cmd = &stages[i];
        int pair[2] = { -1, -1 };
        int saved[2] = { -1, -1 };
        if (cmd->pipe_next) {
            if (pipe(pair) < 0) {
                sh_errno("pipe", NULL, errno);
                goto failed;
            }
        }

        int bad = redirect(0, previous, cmd->input, 0, saved) ||
                  redirect(1, pair[1], cmd->output, cmd->append, saved);
        if (previous >= 0) (void)close(previous);
        if (pair[1] >= 0) (void)close(pair[1]);
        previous = pair[0];
        if (bad) {
            restore(saved);
            goto failed;
        }

        int builtin = is_builtin(cmd->argv[0]);
        if (count == 1U && builtin) {
            status = sh_builtin(cmd->argc, cmd->argv);
            restore(saved);
            return status;
        }
        long pid = builtin ? launch_builtin(cmd, flags) : launch(cmd, flags);
        restore(saved);
        if (pid < 0) {
            int index = (strcmp(cmd->argv[0], "linux") == 0) ? 1 : 0;
            sh_error("sh", cmd->argv[index], pid);
            status = (pid == SYS_ERR_NOENT) ? 127 : 126;
            goto failed;
        }
        pids[started++] = (int)pid;
    }

    if (background) {
        for (size_t i = 0U; i < count; i++) sh_add_job(pids[i], stages[i].argv[0]);
        return 0;
    }

    // The last stage determines the command status. Reap every child.
    int interrupted = 0;
    for (size_t i = 0U; i < count; i++) {
        int raw = 0;
        pid_t waited;
        do {
            waited = waitpid((pid_t)pids[i], &raw, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited != (pid_t)pids[i]) {
            sh_errno("wait", stages[i].argv[0], errno);
            status = 1;
            continue;
        }
        int code = sh_decode_status(raw);
        if (code == 130) interrupted = 1;
        status = code;
    }
    if (interrupted) {
        (void)sh_puts("^C\n");
        return 130;
    }
    if (status) {
        (void)sh_puts("sh: exit status ");
        sh_print_number(status);
        (void)sh_puts("\n");
    }
    return status;

failed:
    if (previous >= 0) (void)close(previous);
    for (size_t i = 0U; i < started; i++) (void)sys_kill(pids[i]);
    for (size_t i = 0U; i < started; i++) {
        while (waitpid((pid_t)pids[i], NULL, 0) < 0 && errno == EINTR) {}
    }
    return status;
}