#ifndef JOS_FS_MODEL_H
#define JOS_FS_MODEL_H

#include "storage_model.h"
#include <stdlib.h>
#include <arch/cpu.h>
#include <arch/time.h>
#include <drivers/core/device.h>
#include <drivers/block/partition.h>
#include <fs/block_nodes.h>
#include <fs/tmpfs.h>
#include <fs/system.h>
#include <fs/devfs.h>
#include <lib/klog.h>
#include <lib/kprintf.h>
#include <lib/panic.h>
#include <mm/kheap.h>

static StorageModel sim;
static VirtioDisk disk;
static _Alignas(4096) UINT8 pages[3*4096];
static Task current;
static Device device;
static unsigned allocations;

UINT64 time_get_ms(void) { return 0; }
UINT64 arch_irq_save(void) { return 0; }
void arch_irq_restore(UINT64 flags) { (void)flags; }
Task* task_current(void) { return &current; }
int task_cwd_in_use(const char* path) { return !strcmp(current.cwd,path); }
int task_cwd_under(const char* path, UINT64 fold) {
    (void)fold;
    size_t n = strlen(path);
    return !strncmp(current.cwd,path,n) && (!current.cwd[n] || current.cwd[n] == '/');
}
void mutex_init(Mutex* m) { m->locked = 0; }
void mutex_lock(Mutex* m) { assert(!m->locked); m->locked = 1; }
void mutex_unlock(Mutex* m) { assert(m->locked); m->locked = 0; }
void* kmalloc(UINT64 n) { ++allocations; return malloc(n); }
void* kzalloc(UINT64 n) { ++allocations; return calloc(1,n); }
void kfree(void* p) { if (p) --allocations; free(p); }
void kpanic(const char* fmt, ...) { (void)fmt; abort(); }
void kprintf(const char* fmt, ...) { (void)fmt; }
void klog_write(LogLevel l, const char* t, const char* fmt, ...) {
    (void)l; (void)t; (void)fmt;
}
size_t kformat(char* out, size_t size, const char* fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    int n = vsnprintf(out,size,fmt,ap);
    va_end(ap);
    assert(n >= 0 && (size_t)n < size);
    return (size_t)n;
}
static UINT32 disks = 1;
UINT32 device_count(void) { return disks; }
const Device* device_at(UINT32 i) { assert(i < disks); return &device; }

#define VOL "/dev/vda1"

static void start_disk(const char* path, int ro) {
    load_model(&sim,path);
    sim.phys = 0x123450000ULL;
    sim.dma = pages;
    if (ro) sim.features |= 32;
    VirtioPort port = {&sim,model_get,model_put,0};
    assert(!virtio_start(&disk,port,pages,sim.phys));
    device = (Device){.bus = BUS_PCI, .name = "virtio-blk", .virtio_type = 2, .block = &disk.block};
    strcpy(current.cwd,"/");
}

#endif
