// Anonymous pipes. Duplicates share VfsFile references, so each endpoint
// receives exactly one release callback after its final descriptor closes.
#include <fs/vfs.h>
#include <arch/cpu.h>
#include <sched/task.h>
#include <mm/kheap.h>
#include <lib/string.h>

#define PIPE_CAPACITY 4096U

typedef struct {
    VfsNode input, output;
    WaitQueue readers, writers;
    int read_open, write_open;
    UINT32 head, used;
    UINT8 bytes[PIPE_CAPACITY];
} Pipe;

static void pipe_wait(WaitQueue* queue) {
    Task* self = task_current();
    self->pipe_wait = 1;
    wq_wait_locked(queue);
    self->pipe_wait = 0;
}

static long pipe_read(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    (void)offset;
    Pipe* p = node->fs_data;
    UINT64 irq = arch_irq_save();
    while (!p->used && p->write_open && !task_current()->interrupted)
        pipe_wait(&p->readers);

    UINT32 n = len < p->used ? (UINT32)len : p->used;
    if (task_current()->interrupted) n = 0;
    for (UINT32 i = 0; i < n; i++) {
        ((UINT8*)buf)[i] = p->bytes[p->head];
        p->head = (p->head + 1U) % PIPE_CAPACITY;
    }
    p->used -= n;
    if (n) wq_wake_all_locked(&p->writers);
    arch_irq_restore(irq);
    return n;  // Empty with no writer is EOF.
}

static long pipe_write(VfsNode* node, UINT64 offset, const void* buf, UINT64 len) {
    (void)offset;
    Pipe* p = node->fs_data;
    // The syscall layer splits larger writes. Wait for the whole chunk so
    // writes through SYS_PIPE_BUF bytes never interleave.
    UINT32 n = len < SYS_PIPE_BUF ? (UINT32)len : SYS_PIPE_BUF;
    UINT64 irq = arch_irq_save();
    while (PIPE_CAPACITY - p->used < n && p->read_open && !task_current()->interrupted)
        pipe_wait(&p->writers);
    if (!p->read_open || task_current()->interrupted) {
        arch_irq_restore(irq);
        return VFS_ERR_PIPE;
    }
    for (UINT32 i = 0; i < n; i++) {
        p->bytes[(p->head + p->used) % PIPE_CAPACITY] = ((const UINT8*)buf)[i];
        p->used++;
    }
    wq_wake_all_locked(&p->readers);
    arch_irq_restore(irq);
    return n;
}

static void pipe_release(VfsNode* node) {
    Pipe* p = node->fs_data;
    UINT64 irq = arch_irq_save();
    if (node == &p->input) {
        p->read_open = 0;
        wq_wake_all_locked(&p->writers);
    } else {
        p->write_open = 0;
        wq_wake_all_locked(&p->readers);
    }
    int done = !p->read_open && !p->write_open;
    arch_irq_restore(irq);
    if (done) kfree(p);
}

static const VfsOps pipe_ops = {
    .read = pipe_read, .write = pipe_write, .release = pipe_release
};

static void init_end(VfsFile* f, VfsNode* node, Pipe* p, UINT32 mode, UINT64 ino) {
    vfs_node_init(node, ino, VFS_NODE_PIPE, 0, &pipe_ops, p);
    f->refs = 1;
    f->flags = mode;
    f->node = node;
    f->offset = 0;
    mutex_init(&f->lock);
}

int vfs_pipe(VfsFile** reader, VfsFile** writer) {
    static UINT64 next_ino = 0x100000000ULL;
    Pipe* p = kmalloc(sizeof(*p));
    VfsFile* in = kmalloc(sizeof(*in));
    VfsFile* out = kmalloc(sizeof(*out));
    if (!p || !in || !out) {
        if (p) kfree(p);
        if (in) kfree(in);
        if (out) kfree(out);
        return VFS_ERR_NOMEM;
    }
    UINT64 irq = arch_irq_save();
    UINT64 ino = next_ino++;
    arch_irq_restore(irq);
    memset(p, 0, sizeof(*p));
    p->read_open = p->write_open = 1;
    wq_init(&p->readers);
    wq_init(&p->writers);
    init_end(in, &p->input, p, VFS_O_RDONLY, ino);
    init_end(out, &p->output, p, VFS_O_WRONLY, ino);
    *reader = in;
    *writer = out;
    return VFS_OK;
}
