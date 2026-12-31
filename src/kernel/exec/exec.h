#ifndef JOS_EXEC_H
#define JOS_EXEC_H

#include <image.h>

// Return codes (0 = success, negative = failure).
#define EXEC_OK              0
#define EXEC_ERR_INVAL      -1
#define EXEC_ERR_FORMAT     -2
#define EXEC_ERR_ARCH       -3
#define EXEC_ERR_RANGE      -4
#define EXEC_ERR_PERM       -5
#define EXEC_ERR_NOMEM      -6
#define EXEC_ERR_IO         -7
#define EXEC_ERR_TOOLARGE   -8
#define EXEC_ERR_SPAWN      -9
#define EXEC_ERR_NOENT     -10
#define EXEC_ERR_RUNTIME   -11
#define EXEC_ERR_MACH      -12
#define EXEC_ERR_INSTALLER -13
#define EXEC_ERR_ABI       -14
#define EXEC_ERR_ANDROID   -15
#define EXEC_ERR_IOS       -16

// Default user-space virtual memory bounds and stack geometry.
#define EXEC_USER_VA_MIN       0x0000000000001000ULL // Never map NULL page (0x0)
#define EXEC_USER_STACK_PAGES  8ULL                  // 32 KiB default user stack
#define EXEC_USER_STACK_TOP    0x0000000001000000ULL // 16 MiB (4 KiB guard below stack)
#define EXEC_MAX_FILE_SIZE     (8ULL * 1024ULL * 1024ULL)

typedef struct {
    ImageFormat format;
    ProcessABI abi;
    UINT64 program_entry; // Target of a user-space runtime, if present
    UINT64 as_root_phys; // Caller owns this until passed to task_create_user()
    UINT64 entry;        // Validated virtual entry point (_start)
    UINT64 user_sp;      // Initial 16-byte aligned user stack pointer
    UINT32 image_pages;  // Number of mapped 4 KiB image pages
    UINT32 stack_pages;  // Number of 4 KiB pages mapped for the user stack
} ExecImage;

// Caches HHDM offset so segment bytes can be copied safely before mapping.
void exec_init(UINT64 hhdm_offset);

void* exec_phys(UINT64 phys);
int exec_load_memory(const UINT8* data, UINT64 size, UINT32 flags, ExecImage* out);

// Convenience helper: loads 'path' from VFS and spawns it as a user task.
// On success returns EXEC_OK and writes the new TID to *out_tid (if non-NULL).
int exec_spawn(const char* path, const char* name, int* out_tid);
int exec_rescue_shell(int* tid);
int exec_spawn_init(int* tid);

// Loads 'path' from VFS, writes argc/argv onto the new process's user stack
// via HHDM (16-byte aligned), and spawns it. Returns EXEC_OK on success.
int exec_spawn_argv(const char* path, const char* name,
                    int argc, const char* const* argv, UINT32 spawn_flags, int* out_tid);

// Converts an EXEC_ERR_* code to a short diagnostic string.
const char* exec_strerror(int err);

#endif
