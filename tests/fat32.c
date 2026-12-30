// Exercise the production VFS, FAT driver, partition scan and VirtIO queue
// through the same memory-backed controller as the raw storage suite.
#define MODEL_SECTORS 75776
#include "storage_model.h"
#include <stdlib.h>
#include <arch/cpu.h>
#include <arch/time.h>
#include <drivers/core/device.h>
#include <drivers/block/partition.h>
#include <fs/block_nodes.h>
#include <fs/tmpfs.h>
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
UINT32 device_count(void) { return 1; }
const Device* device_at(UINT32 i) { assert(!i); return &device; }

#define VOL "/dev/vda1"
#define DIR "/mnt/docs"
#define FILEPATH DIR "/save.txt"
#define CREATE (VFS_O_RDWR | VFS_O_CREAT | VFS_O_EXCL)
static const char message[] = "jOS persists\n";

static void invalid_images(void) {
    UINT8* boot = sim.image+2048*512;
    UINT8* fat = boot+32*512;
    UINT8* other = fat+560*512;
    UINT8* root = other+560*512;
    boot[13] = 3;
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_INVAL);
    boot[13] = 1;
    fat[8] ^= 1;
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_IO);
    fat[8] ^= 1;
    UINT32 link = 2;
    memcpy(fat+8,&link,4);
    memcpy(other+8,&link,4);
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_IO);
    link = 0x0fffffff;
    memcpy(fat+8,&link,4);
    memcpy(other+8,&link,4);
    // A file cannot own the root cluster.
    memcpy(root,"ALIAS   TXT",11);
    root[26] = 2;
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_IO);
    memset(root,0,32);
    // Recover from one bad GPT copy without enabling writes.
    sim.image[1024] ^= 1;
    PartitionTable recovered;
    assert(!partition_scan(&disk.block,&recovered));
    assert(recovered.scheme == PART_GPT_RECOVERED && !recovered.entries[0].fat_test);
    sim.image[1024] ^= 1;
    assert(!sim.writes);
}

static void exercise_files(void) {
    SysFsInfo before, after;
    VfsFile *f, *other;
    assert(vfs_fsinfo(0,&before) == 1 && !before.read_only);
    assert(!vfs_fsinfo(1,&after) && !strcmp(before.device,"vda1"));
    assert(!vfs_mkdir(DIR));
    assert(!vfs_chdir(DIR));
    assert(vfs_umount("/mnt") == VFS_ERR_BUSY);
    assert(!vfs_chdir("/"));
    assert(vfs_open(DIR "/toolong99.txt",CREATE,&f) == VFS_ERR_NAMETOOLONG);
    assert(!vfs_open(DIR "/a.bin",CREATE,&f));
    assert(vfs_open(DIR "/A.BIN",CREATE,&other) == VFS_ERR_EXIST);
    assert(vfs_umount("/mnt") == VFS_ERR_BUSY);
    assert(vfs_unlink(DIR "/a.bin") == VFS_ERR_BUSY);
    assert(vfs_unlink(DIR) == VFS_ERR_NOTEMPTY);
    UINT8 data[1901], result[1901];
    for (unsigned i = 0; i < sizeof(data); ++i) data[i] = (UINT8)(i*13);
    assert(vfs_write(f,data,511) == 511);
    assert(!vfs_open(DIR "/b",CREATE,&other));
    assert(vfs_write(other,"keep",4) == 4); // force a fragmented chain
    assert(!vfs_close(other));
    assert(vfs_write(f,data+511,1390) == 1390);
    assert(!vfs_seek(f,0,VFS_SEEK_SET,0));
    assert(vfs_read(f,result,sizeof(result)) == sizeof(data) && !memcmp(data,result,sizeof(data)));
    assert(!vfs_truncate(f,17));
    assert(!vfs_seek(f,1025,VFS_SEEK_SET,0));
    assert(vfs_write(f,"!",1) == 1);
    assert(!vfs_seek(f,0,VFS_SEEK_SET,0));
    assert(vfs_read(f,result,sizeof(result)) == 1026);
    assert(!memcmp(data,result,17) && result[1025] == '!');
    for (int i = 17; i < 1025; ++i) assert(!result[i]);
    assert(vfs_truncate(f,1ULL << 32) == VFS_ERR_FBIG);
    assert(vfs_truncate(f,0xffffffffU) == VFS_ERR_NOSPC);
    assert(!vfs_close(f));
    assert(!vfs_open(DIR "/b",VFS_O_RDONLY,&other));
    assert(vfs_read(other,result,4) == 4 && !memcmp(result,"keep",4));
    assert(!vfs_close(other));
    assert(!vfs_unlink(DIR "/b"));
    assert(!vfs_unlink(DIR "/a.bin"));
    assert(!vfs_mkdir("/mnt/temp"));
    for (int i = 0; i < 34; ++i) {
        char name[32];
        snprintf(name,sizeof(name),"/mnt/temp/f%d",i);
        assert(!vfs_open(name,CREATE,&f) && !vfs_close(f));
    }
    assert(!vfs_open("/mnt/temp",VFS_O_RDONLY,&f));
    VfsDirent dent;
    for (int i = 0; i < 34; ++i) assert(vfs_readdir(f,&dent) == 1);
    assert(!vfs_readdir(f,&dent) && !vfs_close(f));
    for (int i = 0; i < 34; ++i) {
        char name[32];
        snprintf(name,sizeof(name),"/mnt/temp/f%d",i);
        assert(!vfs_unlink(name));
    }
    assert(!vfs_unlink("/mnt/temp"));
    assert(!vfs_open("/mnt/new",CREATE,&f));
    assert(vfs_write(f,"old",3) == 3 && !vfs_close(f));
    assert(!vfs_open("/mnt/new",VFS_O_RDWR | VFS_O_TRUNC,&f));
    assert(!vfs_open("/mnt/new",VFS_O_WRONLY | VFS_O_APPEND,&other));
    assert(vfs_write(f,message,4) == 4);
    assert(vfs_write(other,message+4,sizeof(message)-5) == sizeof(message)-5);
    VfsStat st;
    assert(!vfs_fstat(f,&st) && st.size == sizeof(message)-1);
    assert(!vfs_close(f) && !vfs_close(other));
    assert(!vfs_rename_file("/mnt/new",DIR "/new"));
    assert(!vfs_rename_file(DIR "/new",FILEPATH));
    assert(vfs_fsinfo(0,&after) == 1 && before.free_bytes-after.free_bytes == 1024);
    assert(!vfs_sync() && sim.writes && sim.writes == sim.flushes);
}

static void read_only(void) {
    VfsFile* f;
    char data[64];
    assert(!vfs_open("/mnt/DOCS/SAVE.TXT",VFS_O_RDONLY,&f));
    assert(vfs_read(f,data,sizeof(data)) == sizeof(message)-1);
    assert(!memcmp(data,message,sizeof(message)-1) && !vfs_close(f));
    assert(vfs_open(FILEPATH,VFS_O_WRONLY | VFS_O_TRUNC,&f) == VFS_ERR_ACCESS);
    assert(vfs_unlink(FILEPATH) == VFS_ERR_ACCESS);
    assert(vfs_mkdir("/mnt/new") == VFS_ERR_ACCESS);
    assert(!vfs_sync());
}

int main(int argc, char** argv) {
    assert(argc == 3);
    int ro = !strcmp(argv[2],"read");
    load_model(&sim,argv[1]);
    sim.phys = 0x123450000ULL;
    sim.dma = pages;
    if (ro) sim.features |= 32;
    VirtioPort port = {&sim,model_get,model_put,0};
    assert(!virtio_start(&disk,port,pages,sim.phys));
    device = (Device){.bus = BUS_PCI, .name = "virtio-blk", .virtio_type = 2, .block = &disk.block};
    vfs_init();
    strcpy(current.cwd,"/");
    assert(!vfs_mount("/",tmpfs_create_root()) && !vfs_mkdir("/mnt"));
    assert(!vfs_mkdir("/other"));
    block_nodes_init();
    assert(!block_lookup("vda1")->ops->write);
    assert(!block_volume("vda") && block_volume("vda1"));
    assert(vfs_umount("/") == VFS_ERR_ACCESS);
    assert(vfs_mount_fat(VOL,"/missing",0) == VFS_ERR_NOENT);
    assert(!vfs_mkdir("/mnt/notempty"));
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_NOTEMPTY);
    assert(!vfs_unlink("/mnt/notempty"));
    unsigned baseline = allocations;
    if (!ro) invalid_images();
    assert(!vfs_mount_fat(VOL,"/mnt",0));
    assert(vfs_mount_fat(VOL,"/other",0) == VFS_ERR_BUSY);
    assert(vfs_unlink("/mnt") == VFS_ERR_BUSY);
    if (!ro) exercise_files();
    else read_only();
    assert(!vfs_umount("/mnt") && allocations == baseline);
    assert(!vfs_mount_fat(VOL,"/mnt",1));
    read_only();
    assert(!vfs_umount("/mnt") && allocations == baseline);
    if (ro) assert(!sim.writes);
    else {
        FILE* file = fopen(argv[1],"r+b");
        assert(file && fwrite(sim.image,1,sizeof(sim.image),file) == sizeof(sim.image));
        fclose(file);
        assert(!vfs_mount_fat(VOL,"/mnt",0));
        // Zero one new cluster, commit the first FAT copy, fail the mirror.
        VfsFile* f;
        assert(!vfs_open("/mnt/failure",CREATE,&f));
        sim.fail_write = sim.writes+3;
        assert(vfs_write(f,"x",1) == VFS_ERR_IO);
        assert(!vfs_close(f));
        sim.fail_write = 0;
        VfsStat st;
        assert(vfs_stat(DIR,&st) == VFS_ERR_IO);
        assert(vfs_sync() == VFS_ERR_IO && vfs_umount("/mnt") == VFS_ERR_IO);
        assert(allocations == baseline);
        assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_IO);
        assert(allocations == baseline);
    }
}
