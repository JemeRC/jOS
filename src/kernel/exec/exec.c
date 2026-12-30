// Shared VFS snapshot, image selection and task launch.
#include <exec/exec.h>
#include <arch/capabilities.h>
#include <fs/system.h>
extern const UserImage g_sh_images[];
#include <exec/elf64.h>
#include <compat/windows/pe64.h>
#include <arch/user_abi.h>
#include <mm/pmm.h>
#include <mm/vmm_arch.h>
#include <mm/kheap.h>
#include <sched/task.h>
#include <fs/vfs.h>
#include <lib/string.h>
#include <lib/kprintf.h>

static UINT64 g_hhdm_offset;
static int g_exec_ready;

void* exec_phys(UINT64 phys) {
    return (void*)(g_hhdm_offset + phys);
}

// Writes 'len' bytes into the new process's mapped user stack via HHDM.
static int write_user_stack_bytes(UINT64 as_root, UINT64 user_va,
                                  const void* src, UINT64 len) {
    const UINT8* s    = (const UINT8*)src;
    UINT64       done = 0ULL;

    while (done < len) {
        UINT64 va      = user_va + done;
        UINT64 page_va = va & ~(PAGE_SIZE - 1ULL);
        UINT64 off     = va & (PAGE_SIZE - 1ULL);
        UINT64 chunk   = PAGE_SIZE - off;
        if (chunk > (len - done)) chunk = len - done;

        UINT64 phys = 0ULL;
        int    w    = 0;
        if (!vmm_arch_user_translate(as_root, page_va, &phys, &w) || !w) {
            return EXEC_ERR_RANGE;
        }
        memcpy((void*)(g_hhdm_offset + phys + off), s + done, (size_t)chunk);
        done += chunk;
    }
    return EXEC_OK;
}

void exec_init(UINT64 hhdm_offset) {
    g_hhdm_offset = hhdm_offset;
    g_exec_ready   = 1;
    boot_trace("[OK] Executable loader initialized (emachine=%u, stack=%llu KiB @ 0x%llx)\n",
            ARCH_ELF_MACHINE,
            (unsigned long long)((EXEC_USER_STACK_PAGES * PAGE_SIZE) / 1024ULL),
            (unsigned long long)EXEC_USER_STACK_TOP);
}

const char* exec_strerror(int err) {
    switch (err) {
        case EXEC_OK:           return "ok";
        case EXEC_ERR_INVAL:    return "invalid argument";
        case EXEC_ERR_FORMAT:   return "invalid executable format";
        case EXEC_ERR_ARCH:     return "architecture mismatch";
        case EXEC_ERR_RANGE:    return "out-of-range offset or VA";
        case EXEC_ERR_PERM:     return "forbidden W+X permissions";
        case EXEC_ERR_NOMEM:    return "out of memory";
        case EXEC_ERR_NOENT:    return "file not found";
        case EXEC_ERR_IO:       return "VFS I/O error";
        case EXEC_ERR_TOOLARGE: return "image exceeds size limit";
        case EXEC_ERR_SPAWN:    return "task_create_user failed";
        case EXEC_ERR_RUNTIME: return "unsupported Windows runtime feature";
        case EXEC_ERR_MACH: return "Mach-O requires a Darwin runtime";
        case EXEC_ERR_INSTALLER: return "Windows Installer database";
        case EXEC_ERR_ABI: return "ABI mismatch";
        default:               return "unknown error";
    }
}

int exec_load_memory(const UINT8* data, UINT64 size, UINT32 flags, ExecImage* out) {
    if (!g_exec_ready || !data || !out) return EXEC_ERR_INVAL;
    if (size > EXEC_MAX_FILE_SIZE) return EXEC_ERR_TOOLARGE;
    ImageInfo info = image_probe(data, size);
    if ((flags & SYS_SPAWN_LINUX) && info.format != IMAGE_ELF64)
        return EXEC_ERR_ABI;
    switch (info.format) {
        case IMAGE_ELF64: {
            int rc = elf64_load_memory(data, size, out);
            if (rc == EXEC_OK && (flags & SYS_SPAWN_LINUX)) out->abi = ABI_LINUX;
            return rc;
        }
        case IMAGE_PE64:
            if (info.cpu != ARCH_IMAGE_CPU) return EXEC_ERR_ARCH;
            return pe64_load_memory(data, size, out);
        case IMAGE_PE32: return EXEC_ERR_RUNTIME;
        case IMAGE_MACH64:
            if (info.cpu != ARCH_IMAGE_CPU) return EXEC_ERR_ARCH;
            return EXEC_ERR_MACH;
        case IMAGE_MACH_FAT: return EXEC_ERR_MACH;
        case IMAGE_INSTALLER: return EXEC_ERR_INSTALLER;
        default: return EXEC_ERR_FORMAT;
    }
}

static int exec_load_vfs(const char* path, UINT32 flags, ExecImage* out) {
    if (!g_exec_ready || !path || !out) return EXEC_ERR_INVAL;

    VfsFile* f = 0;
    int rc = vfs_open(path, VFS_O_RDONLY, &f);
    if (rc == VFS_ERR_NOENT) return EXEC_ERR_NOENT;
    if (rc == VFS_ERR_NOMEM) return EXEC_ERR_NOMEM;
    if (rc != VFS_OK) return EXEC_ERR_IO;

    VfsStat st;
    rc = vfs_fstat(f, &st);
    if (rc != VFS_OK || (UINT32)st.type != SYS_NODE_FILE) {
        vfs_close(f);
        return EXEC_ERR_FORMAT;
    }
    if (st.size < 4) {
        vfs_close(f);
        return EXEC_ERR_FORMAT;
    }
    if (st.size > EXEC_MAX_FILE_SIZE) {
        vfs_close(f);
        return EXEC_ERR_TOOLARGE;
    }

    UINT8* buf = (UINT8*)kmalloc(st.size);
    if (!buf) {
        vfs_close(f);
        return EXEC_ERR_NOMEM;
    }

    UINT64 total = 0ULL;
    while (total < st.size) {
        long n = vfs_read(f, buf + total, st.size - total);
        if (n <= 0L) {
            kfree(buf);
            vfs_close(f);
            return EXEC_ERR_IO;
        }
        total += (UINT64)n;
    }
    vfs_close(f);

    int load_rc = exec_load_memory(buf, total, flags, out);
    kfree(buf);
    return load_rc;
}

// A single stack writer keeps argument limits and alignment identical.
// The Windows runtime gets the PE entry before argc. Linux gets envp and auxv.
static int prepare_stack(ExecImage* image, int argc, const char* const* argv) {
    const UINT64 bottom = EXEC_USER_STACK_TOP - EXEC_USER_STACK_PAGES * PAGE_SIZE;
    UINT64 sp = image->user_sp;
    UINT64 words[SYS_ARGC_MAX + 10U];
    UINT32 n = 0;
    if (image->abi == ABI_WINDOWS) words[n++] = image->program_entry;
    words[n++] = (UINT64)argc;
    for (int i = 0; i < argc; i++) {
        const char* arg = argv[i] ? argv[i] : "";
        UINT64 length = strnlen(arg, SYS_ARG_MAX) + 1U;
        if (length > SYS_ARG_MAX) return EXEC_ERR_TOOLARGE;
        if (sp < bottom + length) return EXEC_ERR_RANGE;
        sp -= length;
        int rc = write_user_stack_bytes(image->as_root_phys, sp, arg, length);
        if (rc != EXEC_OK) return rc;
        words[n++] = sp;
    }
    words[n++] = 0;
    if (image->abi == ABI_LINUX) {
        enum { AT_NULL = 0, AT_PAGESZ = 6, AT_ENTRY = 9 };
        const UINT64 tail[] = { 0, AT_PAGESZ, PAGE_SIZE, AT_ENTRY, image->entry, AT_NULL, 0 };
        memcpy(words + n, tail, sizeof(tail));
        n += sizeof(tail) / sizeof(*tail);
    }
    UINT64 bytes = n * sizeof(*words);
    if (sp < bottom + bytes) return EXEC_ERR_RANGE;
    image->user_sp = (sp - bytes) & ~15ULL;
    return write_user_stack_bytes(image->as_root_phys, image->user_sp, words, bytes);
}

static int start_image(ExecImage loaded, const char* name, int argc,
                       const char* const* argv, UINT32 spawn_flags, int* out_tid) {
    int rc = prepare_stack(&loaded, argc, argv);
    if (rc != EXEC_OK) {
        vmm_arch_user_destroy(loaded.as_root_phys);
        return rc;
    }
    int tid = task_create_user(name, loaded.as_root_phys, loaded.entry,
                               loaded.user_sp, 0ULL, spawn_flags, loaded.abi);
    if (tid < 0) {
        vmm_arch_user_destroy(loaded.as_root_phys);
        return EXEC_ERR_SPAWN;
    }
    if (out_tid) {
        *out_tid = tid;
    }
    return EXEC_OK;
}

int exec_spawn_argv(const char* path, const char* name,
                     int argc, const char* const* argv, UINT32 spawn_flags, int* out_tid) {
    if (argc < 0 || (UINT32)argc > SYS_ARGC_MAX) {
        return EXEC_ERR_INVAL;
    }
    if (argc > 0 && !argv) {
        return EXEC_ERR_INVAL;
    }

    ExecImage loaded;
    int rc = exec_load_vfs(path, spawn_flags, &loaded);
    if (rc != EXEC_OK) return rc;

    return start_image(loaded,name ? name : path,argc,argv,spawn_flags,out_tid);
}

int exec_rescue_shell(int* tid) {
    UserImage sh = g_sh_images[cpu_caps.user_fp];
    ExecImage loaded;
    int rc = exec_load_memory(sh.start,(UINT64)sh.end-(UINT64)sh.start,0,&loaded);
    if (rc != EXEC_OK) return rc;
    const char* argv[] = { "/bin/sh" };
    return start_image(loaded,argv[0],1,argv,0,tid);
}

int exec_spawn_init(int* tid) {
    const char* argv[] = { "/sbin/init" };
    return exec_spawn_argv(argv[0], "init", 1, argv, TASK_SPAWN_INIT, tid);
}

int exec_spawn(const char* path, const char* name, int* out_tid) {
    if (!path) return EXEC_ERR_INVAL;
    const char* argv0[1] = { path };
    return exec_spawn_argv(path, name, 1, argv0, 0, out_tid);
}
