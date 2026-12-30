// File: ./user/shell/sh.h
#ifndef JOS_SH_H
#define JOS_SH_H

#include <stddef.h>
#include <stdint.h>
#include "../jos_user.h"

#define SH_LINE_MAX 256U
#define SH_HISTORY  16U
#define SH_JOBS     16U
#define SH_STAGES   6U

typedef struct {
    char words[SYS_ARGC_MAX][SYS_ARG_MAX];
    char* argv[SYS_ARGC_MAX + 1U];
    int argc;
    char input[SYS_ARG_MAX];
    char output[SYS_ARG_MAX];
    int append;
    int pipe_next;
    int background;
} Command;

enum { LINE_ERROR = -1, LINE_EOF, LINE_OK, LINE_OVERFLOW, LINE_CANCEL };

extern char sh_cwd[SYS_PATH_MAX];
extern char sh_oldpwd[SYS_PATH_MAX];
extern int sh_status;
extern const char* const sh_builtins[];

int sh_write_all(int fd, const void* buf, size_t len);
int sh_puts(const char* text);
int sh_put_u64(uint64_t value);
int sh_decode_status(int raw);

int sh_pipeline(Command* stages, size_t count);
size_t sh_job_slots(void);
void sh_add_job(int pid, const char* name);
int sh_read_line(char* line);
void sh_history(void);
int sh_separator(char c);
int sh_parse(const char** next, Command* cmd);
int sh_builtin(int argc, char** argv);
void sh_collect_jobs(void);
int sh_jobs(int argc, char** argv);
const char* sh_var(const char* key);
void sh_env_refresh(void);
int sh_path_dir(const char** cursor, char* out);
void sh_print_number(long value);
int sh_error(const char* cmd, const char* path, long err);
int sh_errno(const char* cmd, const char* path, int err);
int sh_copy(char* dst, size_t capacity, const char* src);

#endif