// File: ./src/kernel/syscall/syscall.c
// ==============================================================================
// jOS Portable System Call Dispatcher Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Implements file, process, environment and console operations,
//              timer, and scheduler. Copies user buffers page-by-page through
//              HHDM after VA-range and page-table validation (immune to RISC-V
//              SUM, ARM64 PAN, and x86_64 SMAP faults).
// ==============================================================================

#include <syscall/syscall.h>
#include <compat/linux/syscalls.h>

#include <arch/time.h>
#include <arch/user_abi.h>

#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/kheap.h>
#include <mm/vmm_arch.h>

#include <fs/vfs.h>

#include <sched/task.h>

#include <lib/kprintf.h>
#include <lib/string.h>
#include <lib/console.h>
#include <drivers/input.h>
#include <drivers/serial.h>
#include <lib/panic.h>

#include <exec/exec.h>

#define SYS_BOUNCE_SIZE SYS_PIPE_BUF
_Static_assert(SYS_ERR_IO == VFS_ERR_IO && SYS_ERR_NOSPC == VFS_ERR_NOSPC, "storage ABI mismatch");
_Static_assert(SYS_ERR_PIPE == VFS_ERR_PIPE && SYS_ERR_SPIPE == VFS_ERR_SPIPE &&
               SYS_NODE_PIPE == VFS_NODE_PIPE, "pipe ABI mismatch");
#define SYS_INT64_MAX   0x7FFFFFFFFFFFFFFFULL

// Compile-time guarantees keeping syscall_abi.h aligned with VFS definitions.
typedef char abi_chk_err_inval [(SYS_ERR_INVAL       == VFS_ERR_INVAL)       ? 1 : -1];
typedef char abi_chk_err_noent [(SYS_ERR_NOENT       == VFS_ERR_NOENT)       ? 1 : -1];
typedef char abi_chk_err_exist [(SYS_ERR_EXIST       == VFS_ERR_EXIST)       ? 1 : -1];
typedef char abi_chk_err_isdir [(SYS_ERR_ISDIR       == VFS_ERR_ISDIR)       ? 1 : -1];
typedef char abi_chk_err_ndir  [(SYS_ERR_NOTDIR      == VFS_ERR_NOTDIR)      ? 1 : -1];
typedef char abi_chk_err_nemp  [(SYS_ERR_NOTEMPTY    == VFS_ERR_NOTEMPTY)    ? 1 : -1];
typedef char abi_chk_err_acc   [(SYS_ERR_ACCESS      == VFS_ERR_ACCESS)      ? 1 : -1];
typedef char abi_chk_err_nomem [(SYS_ERR_NOMEM       == VFS_ERR_NOMEM)       ? 1 : -1];
typedef char abi_chk_err_busy  [(SYS_ERR_BUSY        == VFS_ERR_BUSY)        ? 1 : -1];
typedef char abi_chk_err_nlong [(SYS_ERR_NAMETOOLONG == VFS_ERR_NAMETOOLONG) ? 1 : -1];
typedef char abi_chk_err_nosys [(SYS_ERR_NOSYS       == VFS_ERR_NOSYS)       ? 1 : -1];
typedef char abi_chk_err_fbig  [(SYS_ERR_FBIG        == VFS_ERR_FBIG)        ? 1 : -1];
typedef char abi_chk_err_mfile [(SYS_ERR_MFILE       == VFS_ERR_MFILE)      ? 1 : -1];
typedef char abi_chk_o_rd      [(SYS_O_RDONLY        == VFS_O_RDONLY)        ? 1 : -1];
typedef char abi_chk_o_wr      [(SYS_O_WRONLY        == VFS_O_WRONLY)        ? 1 : -1];
typedef char abi_chk_o_creat   [(SYS_O_CREAT         == VFS_O_CREAT)         ? 1 : -1];
typedef char abi_chk_o_trunc   [(SYS_O_TRUNC         == VFS_O_TRUNC)         ? 1 : -1];
typedef char abi_chk_o_app     [(SYS_O_APPEND        == VFS_O_APPEND)        ? 1 : -1];
typedef char abi_chk_o_excl    [(SYS_O_EXCL          == VFS_O_EXCL)          ? 1 : -1];
typedef char abi_chk_seek_set  [(SYS_SEEK_SET        == VFS_SEEK_SET)        ? 1 : -1];
typedef char abi_chk_seek_cur  [(SYS_SEEK_CUR        == VFS_SEEK_CUR)        ? 1 : -1];
typedef char abi_chk_seek_end  [(SYS_SEEK_END        == VFS_SEEK_END)        ? 1 : -1];
typedef char abi_chk_name_max  [(SYS_NAME_MAX        == VFS_NAME_MAX)        ? 1 : -1];
typedef char abi_chk_path_max  [(SYS_PATH_MAX        == VFS_PATH_MAX)        ? 1 : -1];

static UINT64 g_hhdm_offset = 0ULL;
static int    g_sys_ready   = 0;


// ==============================================================================
// 0. SAFE USER <-> KERNEL COPY HELPERS (STRICT PTE_U / PTE_W ENFORCEMENT)
// ==============================================================================

static int copy_from_user(UINT64 user_addr, void* kdst, UINT64 len, int from_user) {
    if (len == 0ULL) return SYS_OK;
    if (user_addr == 0ULL || !kdst) return SYS_ERR_FAULT;

    UINT8* dst = (UINT8*)kdst;
    if (!from_user) {
        const UINT8* src = (const UINT8*)(unsigned long)user_addr;
        for (UINT64 i = 0ULL; i < len; i++) {
            dst[i] = src[i];
        }
        return SYS_OK;
    }

    if (user_addr >= ARCH_USER_LIMIT || len > (ARCH_USER_LIMIT - user_addr)) {
        return SYS_ERR_FAULT;
    }

    Task*  self    = task_current();
    UINT64 as_root = self ? self->as_root_phys : 0ULL;
    if (as_root == 0ULL) return SYS_ERR_FAULT;

    UINT64 max_phys = pmm_get_highest_phys();
    UINT64 done     = 0ULL;
    while (done < len) {
        UINT64 va      = user_addr + done;
        UINT64 page_va = va & ~(PAGE_SIZE - 1ULL);
        UINT64 off     = va & (PAGE_SIZE - 1ULL);
        UINT64 chunk   = PAGE_SIZE - off;
        if (chunk > (len - done)) chunk = len - done;

        UINT64 phys = 0ULL;
        int    w    = 0;
        if (!vmm_arch_user_translate(as_root, page_va, &phys, &w) ||
            phys == 0ULL || phys >= max_phys || (max_phys - phys) < PAGE_SIZE) {
            return SYS_ERR_FAULT;
        }

        const UINT8* src = (const UINT8*)(g_hhdm_offset + phys + off);
        for (UINT64 i = 0ULL; i < chunk; i++) {
            dst[done + i] = src[i];
        }
        done += chunk;
    }
    return SYS_OK;
}

// With no source this walks the same writable mappings without modifying
// them. Tasks own their page tables and cannot unmap them during a syscall.
static int check_or_copy_output(UINT64 user_addr, const void* ksrc, UINT64 len, int from_user) {
    if (len == 0ULL) return SYS_OK;
    if (user_addr == 0ULL) return SYS_ERR_FAULT;

    const UINT8* src = (const UINT8*)ksrc;
    if (!from_user) {
        if (!src) return SYS_OK;
        UINT8* dst = (UINT8*)(unsigned long)user_addr;
        for (UINT64 i = 0ULL; i < len; i++) {
            dst[i] = src[i];
        }
        return SYS_OK;
    }

    if (user_addr >= ARCH_USER_LIMIT || len > (ARCH_USER_LIMIT - user_addr)) {
        return SYS_ERR_FAULT;
    }

    Task*  self    = task_current();
    UINT64 as_root = self ? self->as_root_phys : 0ULL;
    if (as_root == 0ULL) return SYS_ERR_FAULT;

    UINT64 max_phys = pmm_get_highest_phys();
    UINT64 done     = 0ULL;
    while (done < len) {
        UINT64 va      = user_addr + done;
        UINT64 page_va = va & ~(PAGE_SIZE - 1ULL);
        UINT64 off     = va & (PAGE_SIZE - 1ULL);
        UINT64 chunk   = PAGE_SIZE - off;
        if (chunk > (len - done)) chunk = len - done;

        UINT64 phys = 0ULL;
        int    w    = 0;
        if (!vmm_arch_user_translate(as_root, page_va, &phys, &w) ||
            !w || phys == 0ULL || phys >= max_phys || (max_phys - phys) < PAGE_SIZE) {
            return SYS_ERR_FAULT;
        }

        if (src) {
            UINT8* dst = (UINT8*)(g_hhdm_offset + phys + off);
            for (UINT64 i = 0ULL; i < chunk; i++) dst[i] = src[done + i];
        }
        done += chunk;
    }
    return SYS_OK;
}

static int copy_to_user(UINT64 addr, const void* src, UINT64 len, int from_user) {
    return check_or_copy_output(addr, src, len, from_user);
}

static int check_output(UINT64 addr, UINT64 len, int from_user) {
    return check_or_copy_output(addr, 0, len, from_user);
}

static int copy_str_from_user(UINT64 user_addr, char* kdst,
                              UINT64 max_len, int from_user) {
    if (user_addr == 0ULL || !kdst || max_len == 0ULL) return SYS_ERR_FAULT;

    if (!from_user) {
        const char* src = (const char*)(unsigned long)user_addr;
        for (UINT64 i = 0ULL; i < max_len; i++) {
            kdst[i] = src[i];
            if (src[i] == '\0') return SYS_OK;
        }
        kdst[max_len - 1ULL] = '\0';
        return SYS_ERR_NAMETOOLONG;
    }

    if (user_addr >= ARCH_USER_LIMIT) return SYS_ERR_FAULT;

    Task*  self    = task_current();
    UINT64 as_root = self ? self->as_root_phys : 0ULL;
    if (as_root == 0ULL) return SYS_ERR_FAULT;

    UINT64       max_phys    = pmm_get_highest_phys();
    UINT64       cached_page = ~0ULL;
    const UINT8* h_page      = 0;

    for (UINT64 i = 0ULL; i < max_len; i++) {
        if (i > (ARCH_USER_LIMIT - 1ULL - user_addr)) {
            return SYS_ERR_FAULT;
        }
        UINT64 va      = user_addr + i;
        UINT64 page_va = va & ~(PAGE_SIZE - 1ULL);
        UINT64 off     = va & (PAGE_SIZE - 1ULL);

        if (page_va != cached_page) {
            UINT64 phys = 0ULL;
            int    w    = 0;
            if (!vmm_arch_user_translate(as_root, page_va, &phys, &w) ||
                phys == 0ULL || phys >= max_phys || (max_phys - phys) < PAGE_SIZE) {
                return SYS_ERR_FAULT;
            }
            cached_page = page_va;
            h_page      = (const UINT8*)(g_hhdm_offset + phys);
        }

        char ch = (char)h_page[off];
        kdst[i] = ch;
        if (ch == '\0') return SYS_OK;
    }
    kdst[max_len - 1ULL] = '\0';
    return SYS_ERR_NAMETOOLONG;
}

static void fill_sys_stat(SysStat* dst, const VfsStat* src) {
    dst->ino  = src->ino;
    dst->type = (UINT32)src->type;
    dst->mode = src->mode;
    dst->size = src->size;
}

// ==============================================================================
// 1. INDIVIDUAL SYSCALL HANDLERS
// ==============================================================================

static void heap_release(Task* self, UINT64 begin, UINT64 end) {
    for (UINT64 va = begin; va < end; va += PAGE_SIZE) {
        UINT64 phys = vmm_arch_user_unmap_4kb(self->as_root_phys, va);
        if (!phys) PANIC("Missing user heap mapping");
        pmm_free_page(phys);
    }
}

// One task owns each user root. Publish the new break only after all pages
// have been mapped. An unsuccessful growth leaves the old heap intact.
static long sys_brk(Task* self, UINT64 target) {
    if (!self->as_root_phys) return SYS_ERR_INVAL;
    if (!target) return (long)self->user_brk;
    if (target < SYS_HEAP_BASE || target > SYS_HEAP_LIMIT) return SYS_ERR_NOMEM;

    UINT64 old_end = (self->user_brk + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    UINT64 new_end = (target + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    for (UINT64 va = old_end; va < new_end; va += PAGE_SIZE) {
        UINT64 phys = pmm_alloc_page_zero();
        if (!phys || !vmm_arch_user_map_4kb(self->as_root_phys, va, phys,
                                             VMM_FLAG_USER | VMM_FLAG_WRITE)) {
            if (phys) pmm_free_page(phys);
            heap_release(self, old_end, va);
            return SYS_ERR_NOMEM;
        }
    }
    if (new_end < old_end) heap_release(self, new_end, old_end);
    self->user_brk = target;
    return (long)target;
}

static long sys_write(Task* self, int fd, UINT64 buf_user, UINT64 len, int from_user) {
    VfsFile* f = task_fd_get(self, fd);
    if (!f) return SYS_ERR_BADF;
    if (len == 0ULL) return 0L;
    if (len > SYS_INT64_MAX) return SYS_ERR_INVAL;

    // A single append must not be interleaved at bounce-buffer boundaries.
    // Limit temporary storage and return a short count on very large writes.
    if (f->node->type == VFS_NODE_FILE && (f->flags & VFS_O_APPEND) &&
        len > SYS_BOUNCE_SIZE) {
        UINT64 chunk = len < 65536ULL ? len : 65536ULL;
        UINT8* data = kmalloc(chunk);
        if (!data) return SYS_ERR_NOMEM;
        int rc = copy_from_user(buf_user, data, chunk, from_user);
        long written = rc == SYS_OK ? vfs_write(f, data, chunk) : rc;
        kfree(data);
        return written;
    }

    UINT8  kbuf[SYS_BOUNCE_SIZE];
    UINT64 total = 0ULL;

    while (total < len) {
        UINT64 chunk = len - total;
        if (chunk > sizeof(kbuf)) chunk = sizeof(kbuf);

        int rc = copy_from_user(buf_user + total, kbuf, chunk, from_user);
        if (rc != SYS_OK) {
            return (total > 0ULL) ? (long)total : (long)rc;
        }

        long n = vfs_write(f, kbuf, chunk);
        if (n < 0L) {
            return (total > 0ULL) ? (long)total : n;
        }
        total += (UINT64)n;
        if ((UINT64)n < chunk) {
            break;
        }
    }
    return (long)total;
}

static long sys_read(Task* self, int fd, UINT64 buf_user, UINT64 len, int from_user) {
    VfsFile* f = task_fd_get(self, fd);
    if (!f) return SYS_ERR_BADF;
    if (len == 0ULL) return 0L;
    if (len > SYS_INT64_MAX) return SYS_ERR_INVAL;

    UINT8  kbuf[SYS_BOUNCE_SIZE];
    UINT64 total = 0ULL;

    while (total < len) {
        UINT64 chunk = len - total;
        if (chunk > sizeof(kbuf)) chunk = sizeof(kbuf);

        if (check_output(buf_user + total, chunk, from_user) != SYS_OK)
            return total ? (long)total : SYS_ERR_FAULT;

        long n = vfs_read(f, kbuf, chunk);
        if (n < 0L) {
            return (total > 0ULL) ? (long)total : n;
        }
        if (n == 0L) {
            break;
        }

        int rc = copy_to_user(buf_user + total, kbuf, (UINT64)n, from_user);
        if (rc != SYS_OK) {
            return (total > 0ULL) ? (long)total : (long)rc;
        }
        total += (UINT64)n;
        if (f->node->type == VFS_NODE_PIPE || (UINT64)n < chunk) {
            break;
        }
    }
    return (long)total;
}

static int resolve_path(UINT64 addr, char* out, int from_user) {
    char raw[SYS_PATH_MAX];
    int rc = copy_str_from_user(addr, raw, sizeof(raw), from_user);
    return rc == SYS_OK ? vfs_task_path(raw, out) : rc;
}

static long sys_chdir(UINT64 addr, int from_user) {
    char raw[SYS_PATH_MAX];
    int rc = copy_str_from_user(addr, raw, sizeof(raw), from_user);
    return rc == SYS_OK ? vfs_chdir(raw) : rc;
}

static long sys_getcwd(Task* self, UINT64 buf, UINT64 size, int from_user) {
    UINT64 len = strlen(self->cwd);
    if (!buf) return SYS_ERR_FAULT;
    if (size <= len) return SYS_ERR_NAMETOOLONG;
    int rc = copy_to_user(buf, self->cwd, len + 1U, from_user);
    return rc == SYS_OK ? (long)len : rc;
}

static long sys_rename(UINT64 from, UINT64 to, int from_user) {
    char src[SYS_PATH_MAX], dst[SYS_PATH_MAX];
    int rc = resolve_path(from, src, from_user);
    if (rc != SYS_OK) return rc;
    rc = resolve_path(to, dst, from_user);
    return rc == SYS_OK ? vfs_rename_file(src, dst) : rc;
}

static long sys_env_set(Task* self, UINT64 key, UINT64 value, int from_user) {
    SysEnvVar var = {0};
    int rc = copy_str_from_user(key, var.name, sizeof(var.name), from_user);
    if (rc != SYS_OK) return rc;
    if (!var.name[0]) return SYS_ERR_INVAL;
    for (UINT32 i = 0; var.name[i]; i++) {
        char c = var.name[i];
        if (c != '_' && !(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
            !(i && c >= '0' && c <= '9')) return SYS_ERR_INVAL;
    }
    if (value) {
        rc = copy_str_from_user(value, var.value, sizeof(var.value), from_user);
        if (rc != SYS_OK) return rc;
    }
    SysEnvVar* free_slot = 0;
    for (UINT32 i = 0; i < SYS_ENV_MAX; i++) {
        SysEnvVar* entry = &self->env[i];
        if (!strcmp(entry->name, var.name)) {
            if (value) *entry = var;
            else memset(entry, 0, sizeof(*entry));
            return SYS_OK;
        }
        if (!entry->name[0] && !free_slot) free_slot = entry;
    }
    if (!value) return SYS_OK;
    if (!free_slot) return SYS_ERR_NOMEM;
    *free_slot = var;
    return SYS_OK;
}

static long sys_open(Task* self, UINT64 path_user, UINT32 flags, int from_user) {
    if ((flags & ~SYS_O_ALL) != 0U) return SYS_ERR_INVAL;

    char kpath[SYS_PATH_MAX];
    int rc = resolve_path(path_user, kpath, from_user);
    if (rc != SYS_OK) return rc;

    return task_fd_open(self, kpath, flags);
}

static long sys_pipe(Task* self, UINT64 pair, int from_user) {
    int fd[2];
    UINT32 count = 0;
    if (!pair || check_output(pair, sizeof(fd), from_user) != SYS_OK) return SYS_ERR_FAULT;
    for (UINT32 i = 0; i < TASK_MAX_FDS && count < 2; i++)
        if (!self->fds[i]) fd[count++] = (int)i;
    if (count < 2) return SYS_ERR_MFILE;

    VfsFile *reader, *writer;
    int rc = vfs_pipe(&reader, &writer);
    if (rc != VFS_OK) return rc;
    rc = copy_to_user(pair, fd, sizeof(fd), from_user);
    if (rc != SYS_OK) {
        vfs_close(reader);
        vfs_close(writer);
        return rc;
    }
    self->fds[fd[0]] = reader;
    self->fds[fd[1]] = writer;
    return SYS_OK;
}

static long sys_close(Task* self, int fd) {
    if (fd < 0 || (UINT32)fd >= TASK_MAX_FDS) return SYS_ERR_BADF;
    int rc = task_fd_close(self, fd);
    return (rc == VFS_ERR_NOENT) ? SYS_ERR_BADF : (long)rc;
}

static long sys_fcntl(Task* self, int fd, UINT64 cmd, UINT64 arg) {
    VfsFile* f = task_fd_get(self, fd);
    if (!f) return SYS_ERR_BADF;
    switch (cmd) {
        case SYS_F_DUPFD:
            if (arg >= TASK_MAX_FDS) return SYS_ERR_INVAL;
            return task_fd_dup(self, fd, (int)arg, 0);
        case SYS_F_GETFD:
            return self->fd_flags[fd];
        case SYS_F_SETFD:
            if (arg & ~(UINT64)SYS_FD_CLOEXEC) return SYS_ERR_INVAL;
            self->fd_flags[fd] = (UINT8)arg;
            return SYS_OK;
        case SYS_F_GETFL:
            return f->flags & (VFS_O_RDWR | VFS_O_APPEND);
        case SYS_F_SETFL:
            if ((arg & SYS_O_APPEND) && f->node->ops && f->node->ops->positioned)
                return SYS_ERR_INVAL;
            // Status flags are shared by all aliases. Access mode is fixed.
            if (arg & ~(UINT64)(SYS_O_RDWR | SYS_O_APPEND)) return SYS_ERR_INVAL;
            f->flags = (f->flags & ~VFS_O_APPEND) | ((UINT32)arg & VFS_O_APPEND);
            return SYS_OK;
        default:
            return SYS_ERR_INVAL;
    }
}

static long sys_seek(Task* self, int fd, long offset, int whence) {
    VfsFile* f = task_fd_get(self, fd);
    if (!f) return SYS_ERR_BADF;

    UINT64 new_pos = 0ULL;
    int rc = vfs_seek(f, offset, whence, &new_pos);
    if (rc != VFS_OK) return rc;
    return (long)new_pos;
}

static long sys_stat(UINT64 path_user, UINT64 st_user, int from_user) {
    if (st_user == 0ULL) return SYS_ERR_FAULT;

    char kpath[SYS_PATH_MAX];
    int rc = resolve_path(path_user, kpath, from_user);
    if (rc != SYS_OK) return rc;

    VfsStat vst;
    rc = vfs_stat(kpath, &vst);
    if (rc != VFS_OK) return rc;

    SysStat sst;
    fill_sys_stat(&sst, &vst);
    return copy_to_user(st_user, &sst, sizeof(sst), from_user);
}

static long sys_fstat(Task* self, int fd, UINT64 st_user, int from_user) {
    if (st_user == 0ULL) return SYS_ERR_FAULT;

    VfsFile* f = task_fd_get(self, fd);
    if (!f) return SYS_ERR_BADF;

    VfsStat vst;
    int rc = vfs_fstat(f, &vst);
    if (rc != VFS_OK) return rc;

    SysStat sst;
    fill_sys_stat(&sst, &vst);
    return copy_to_user(st_user, &sst, sizeof(sst), from_user);
}

static long sys_mkdir(UINT64 path_user, int from_user) {
    // A final slash on a newly created directory is valid.
    char raw[SYS_PATH_MAX], kpath[SYS_PATH_MAX];
    int rc = copy_str_from_user(path_user, raw, sizeof(raw), from_user);
    if (rc != SYS_OK) return rc;
    UINT64 n = strlen(raw);
    while (n > 1 && raw[n - 1] == '/') raw[--n] = 0;
    rc = vfs_task_path(raw, kpath);
    if (rc != SYS_OK) return rc;
    return vfs_mkdir(kpath);
}

static long sys_unlink(UINT64 path_user, int from_user) {
    char raw[SYS_PATH_MAX], kpath[SYS_PATH_MAX];
    int rc = copy_str_from_user(path_user, raw, sizeof(raw), from_user);
    if (rc != SYS_OK) return rc;
    UINT64 end = strlen(raw);
    while (end && raw[end - 1] == '/') end--;
    UINT64 start = end;
    while (start && raw[start - 1] != '/') start--;
    if ((end - start == 1 && raw[start] == '.') ||
        (end - start == 2 && raw[start] == '.' && raw[start + 1] == '.'))
        return SYS_ERR_INVAL;
    rc = vfs_task_path(raw, kpath);
    if (rc != SYS_OK) return rc;
    return vfs_unlink(kpath);
}

static long sys_readdir(Task* self, int fd, UINT64 ent_user, int from_user) {
    if (ent_user == 0ULL) return SYS_ERR_FAULT;

    VfsFile* f = task_fd_get(self, fd);
    if (!f) return SYS_ERR_BADF;

    if (check_output(ent_user, sizeof(SysDirent), from_user) != SYS_OK)
        return SYS_ERR_FAULT;

    VfsDirent vent = {0};
    int rc = vfs_readdir(f, &vent);
    if (rc <= 0) return rc;

    SysDirent sent = {0};
    sent.ino      = vent.ino;
    sent.type     = (UINT32)vent.type;
    sent.reserved = 0U;
    sent.size     = vent.size;
    for (UINT32 i = 0U; i < (SYS_NAME_MAX + 1U); i++) {
        sent.name[i] = vent.name[i];
    }

    int crc = copy_to_user(ent_user, &sent, sizeof(sent), from_user);
    return (crc == SYS_OK) ? 1L : (long)crc;
}

static long sys_spawn(UINT64 path_user, UINT64 argv_user, UINT64 flags, int from_user) {
    if (flags & ~(UINT64)(SYS_SPAWN_BACKGROUND | SYS_SPAWN_PIPELINE | SYS_SPAWN_LINUX)) return SYS_ERR_INVAL;
    char kpath[SYS_PATH_MAX];
    int rc = resolve_path(path_user, kpath, from_user);
    if (rc != SYS_OK) return rc;

    char*       kargv[SYS_ARGC_MAX];
    int         argc = 0;

    if (argv_user != 0ULL) {
        for (UINT32 i = 0U; i <= SYS_ARGC_MAX; i++) {
            UINT64 uptr = 0ULL;
            rc = copy_from_user(argv_user + ((UINT64)i * sizeof(UINT64)),
                                &uptr, sizeof(UINT64), from_user);
            if (rc != SYS_OK) {
                for (int j = 0; j < argc; j++) kfree(kargv[j]);
                return rc;
            }
            if (uptr == 0ULL) break;
            if (i == SYS_ARGC_MAX) {
                for (int j = 0; j < argc; j++) kfree(kargv[j]);
                return SYS_ERR_INVAL;
            }

            char* arg_buf = (char*)kmalloc(SYS_ARG_MAX);
            if (!arg_buf) {
                for (int j = 0; j < argc; j++) kfree(kargv[j]);
                return SYS_ERR_NOMEM;
            }
            rc = copy_str_from_user(uptr, arg_buf, SYS_ARG_MAX, from_user);
            if (rc != SYS_OK) {
                kfree(arg_buf);
                for (int j = 0; j < argc; j++) kfree(kargv[j]);
                return rc;
            }
            kargv[argc++] = arg_buf;
        }
    } else {
        char* arg0 = (char*)kmalloc(SYS_PATH_MAX);
        if (!arg0) return SYS_ERR_NOMEM;
        for (UINT32 i = 0U; i < SYS_PATH_MAX; i++) {
            arg0[i] = kpath[i];
            if (kpath[i] == '\0') break;
        }
        kargv[argc++] = arg0;
    }

    int tid = -1;
    int erc = exec_spawn_argv(kpath, kpath, argc,
                               (const char* const*)kargv, (UINT32)flags, &tid);

    for (int j = 0; j < argc; j++) {
        kfree(kargv[j]);
    }

    if (erc != EXEC_OK) {
        if (erc == EXEC_ERR_NOENT) return SYS_ERR_NOENT;
        if (erc == EXEC_ERR_SPAWN) return SYS_ERR_BUSY;
        if (erc == EXEC_ERR_TOOLARGE) return SYS_ERR_FBIG;
        if (erc == EXEC_ERR_ARCH) return SYS_ERR_ARCH;
        if (erc == EXEC_ERR_MACH) return SYS_ERR_DARWIN;
        if (erc == EXEC_ERR_INSTALLER) return SYS_ERR_INSTALLER;
        if (erc == EXEC_ERR_RUNTIME) return SYS_ERR_WINRT;
        if (erc == EXEC_ERR_ANDROID) return SYS_ERR_ANDROID;
        if (erc == EXEC_ERR_IOS) return SYS_ERR_IOS;
        if (erc == EXEC_ERR_ABI) return SYS_ERR_ABI;
        if (erc == EXEC_ERR_NOMEM) return SYS_ERR_NOMEM;
        return SYS_ERR_INVAL;
    }
    return (long)tid;
}

static long sys_wait(int pid, UINT64 out_code_user, UINT64 flags, int from_user) {
    if (flags & ~(UINT64)SYS_WAIT_NOHANG) return SYS_ERR_INVAL;
    if (pid == 1) return SYS_ERR_NOENT;
    if (pid != -1 && pid < 2) return SYS_ERR_INVAL;
    if (out_code_user && check_output(out_code_user, sizeof(int), from_user) != SYS_OK)
        return SYS_ERR_FAULT;
    if (pid == -1) {
        pid = task_wait_any((flags & SYS_WAIT_NOHANG) != 0);
        if (pid < 0) return SYS_ERR_NOENT;
        if (!pid) return 0;
    } else if (flags & SYS_WAIT_NOHANG) {
        int state = task_child_status(pid);
        if (state < 0) return SYS_ERR_NOENT;
        if (!state) return 0;
    }

    int code = 0;
    if (!task_join_code(pid, &code)) {
        return SYS_ERR_NOENT;
    }
    if (out_code_user != 0ULL) {
        int rc = copy_to_user(out_code_user, &code, sizeof(code), from_user);
        if (rc != SYS_OK) return rc;
    }
    return (long)pid;
}

// ==============================================================================
// 2. PUBLIC DISPATCH API
// ==============================================================================

void syscall_init(UINT64 hhdm_offset) {
    g_hhdm_offset = hhdm_offset;
    g_sys_ready   = 1;
    boot_trace("[OK] Syscall dispatcher initialized (count=%u, fd_limit=%u)\n",
            SYS_COUNT, TASK_MAX_FDS);
}

static long syscall_dispatch_internal(UINT64 num,
                                      UINT64 a0, UINT64 a1, UINT64 a2,
                                      UINT64 a3, UINT64 a4, UINT64 a5,
                                      int from_user) {
    (void)a3; (void)a4; (void)a5;

    if (!g_sys_ready) {
        PANIC("SYSCALL: dispatched before syscall_init()");
    }

    Task* self = task_current();
    if (!self) return SYS_ERR_INVAL;

    switch (num) {
        case SYS_EXIT:
            task_exit_code((int)a0);
            return 0L; // Unreachable

        case SYS_WRITE:
            return sys_write(self, (int)a0, a1, a2, from_user);

        case SYS_READ:
            return sys_read(self, (int)a0, a1, a2, from_user);

        case SYS_OPEN:
            return sys_open(self, a0, (UINT32)a1, from_user);

        case SYS_CLOSE:
            return sys_close(self, (int)a0);

        case SYS_SEEK:
            return sys_seek(self, (int)a0, (long)a1, (int)a2);

        case SYS_STAT:
            return sys_stat(a0, a1, from_user);

        case SYS_PIPE:
            return sys_pipe(self, a0, from_user);

        case SYS_BRK:
            return sys_brk(self, a0);

        case SYS_GETPPID:
            return (long)self->parent_id;

        case SYS_FTRUNCATE: {
            VfsFile* file = task_fd_get(self, (int)a0);
            if (!file || !(file->flags & VFS_O_WRONLY)) return SYS_ERR_BADF;
            if ((long)a1 < 0 || file->node->type != VFS_NODE_FILE) return SYS_ERR_INVAL;
            return vfs_truncate(file, a1);
        }

        case SYS_FCNTL:
            return sys_fcntl(self, (int)a0, a1, a2);

        case SYS_DUP2:
            return task_fd_dup(self, (int)a0, (int)a1, 1);

        case SYS_FSTAT:
            return sys_fstat(self, (int)a0, a1, from_user);

        case SYS_MKDIR:
            return sys_mkdir(a0, from_user);

        case SYS_UNLINK:
            return sys_unlink(a0, from_user);

        case SYS_READDIR:
            return sys_readdir(self, (int)a0, a1, from_user);

        case SYS_YIELD:
            task_yield();
            return SYS_OK;

        case SYS_SLEEP_MS:
            task_sleep_ms(a0);
            return SYS_OK;

        case SYS_GETPID:
            return (long)self->id;

        case SYS_UPTIME_MS:
            return (long)time_get_ms();
        
        case SYS_SPAWN:
            return sys_spawn(a0, a1, a2, from_user);

        case SYS_WAIT:
            return sys_wait((int)a0, a1, a2, from_user);

        case SYS_CHDIR:
            return sys_chdir(a0, from_user);

        case SYS_GETCWD:
            return sys_getcwd(self, a0, a1, from_user);

        case SYS_MOUNT: {
            if (a2 > 1) return SYS_ERR_INVAL;
            char device[SYS_PATH_MAX], path[SYS_PATH_MAX];
            int rc = resolve_path(a0,device,from_user);
            if (!rc) rc = resolve_path(a1,path,from_user);
            return rc ? rc : vfs_mount_disk(device,path,(int)a2);
        }
        case SYS_UMOUNT: {
            char path[SYS_PATH_MAX];
            int rc = resolve_path(a0,path,from_user);
            return rc ? rc : vfs_umount(path);
        }
        case SYS_SYNC:
            return vfs_sync();
        case SYS_FSINFO: {
            SysFsInfo info;
            int rc = vfs_fsinfo(a0,&info);
            if (rc <= 0) return rc;
            rc = copy_to_user(a1,&info,sizeof(info),from_user);
            return rc ? rc : 1;
        }
        case SYS_RENAME:
            return sys_rename(a0, a1, from_user);

        case SYS_ENV_GET:
            if (a0 >= SYS_ENV_MAX) return SYS_ERR_INVAL;
            return copy_to_user(a1, &self->env[a0], sizeof(SysEnvVar), from_user);

        case SYS_ENV_SET:
            return sys_env_set(self, a0, a1, from_user);

        case SYS_CLEAR:
            console_clear();
            serial_puts("\033[2J\033[H");
            return SYS_OK;

        case SYS_PS:
            sched_dump_tasks();
            return SYS_OK;

        case SYS_FREE_PAGES:
            return (long)pmm_get_free_pages();

        case SYS_KILL:
            if (a0 > 0x7FFFFFFFULL || !task_interrupt_child((int)a0))
                return SYS_ERR_NOENT;
            input_wake_readers();
            return SYS_OK;

        default:
            return SYS_ERR_NOSYS;
    }
}

long syscall_user_operation(UINT64 op, UINT64 a, UINT64 b, UINT64 c) {
    return syscall_dispatch_internal(op, a, b, c, 0, 0, 0, 1);
}

long syscall_dispatch_from_user(UINT64 num,
                                UINT64 a0, UINT64 a1, UINT64 a2,
                                UINT64 a3, UINT64 a4, UINT64 a5) {
    task_check_interrupt();
    long result;
    switch (task_current()->abi) {
        case ABI_LINUX:
            result = linux_dispatch(num, a0, a1, a2);
            break;
        case ABI_JOS:
        case ABI_WINDOWS: // User-mode PE runtime uses native jOS calls.
            result = syscall_dispatch_internal(num, a0, a1, a2, a3, a4, a5, 1);
            break;
        default: result = SYS_ERR_ABI;
    }
    task_check_interrupt();
    return result;
}

long syscall_dispatch_kernel(UINT64 num,
                             UINT64 a0, UINT64 a1, UINT64 a2,
                             UINT64 a3, UINT64 a4, UINT64 a5) {
    return syscall_dispatch_internal(num, a0, a1, a2, a3, a4, a5, 0);
}
