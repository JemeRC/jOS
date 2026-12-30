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
#include <fs/system.h>
#include <fs/devfs.h>
#include <lib/klog.h>
#include <lib/kprintf.h>
#include <lib/panic.h>
#include <mm/kheap.h>

// The host model exercises the real boot installer with small binary fixtures.
const UINT8 g_user_fp_max = 0;
static const UINT8 program[] = "jOS ELF";
#define BIN(name) const UserImage g_##name##_images[] = {{program,program+sizeof(program)-1}}
BIN(init);
BIN(echo);
BIN(ls);
BIN(cat);
BIN(sleep);
BIN(sh);
#undef BIN

VfsNode* devfs_create_root(void) {
    block_nodes_init();
    return tmpfs_create_root();
}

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

static void exercise_cache(void) {
    // More sectors than cache slots. A sequential reread must fetch evicted
    // sectors while repeated accesses to the final sector stay in memory.
    VfsFile* f;
    UINT8 data[40*512], result[sizeof(data)];
    for (unsigned i = 0; i < sizeof(data); ++i) data[i] = (UINT8)(i/512 + i);
    assert(!vfs_open("/mnt/cache",CREATE,&f));
    assert(vfs_write(f,data,sizeof(data)) == sizeof(data));
    UINT32 reads = sim.reads;
    assert(!vfs_seek(f,0,VFS_SEEK_SET,0));
    assert(vfs_read(f,result,sizeof(result)) == sizeof(result));
    assert(!memcmp(result,data,sizeof(data)) && sim.reads > reads);
    // Seeking from the end reloads the directory entry evicted by the scan.
    assert(!vfs_seek(f,-512,VFS_SEEK_END,0));
    assert(vfs_read(f,result,512) == 512);
    reads = sim.reads;
    for (int i = 0; i < 100; ++i) {
        assert(!vfs_seek(f,-512,VFS_SEEK_END,0));
        assert(vfs_read(f,result,512) == 512);
        assert(!memcmp(result,data+sizeof(data)-512,512));
    }
    assert(sim.reads == reads);
    UINT32 writes = sim.writes;
    assert(!vfs_seek(f,-2,VFS_SEEK_END,0) && vfs_write(f,"ok",2) == 2);
    assert(sim.writes > writes && sim.writes == sim.flushes);
    assert(!vfs_seek(f,-2,VFS_SEEK_END,0) && vfs_read(f,result,2) == 2);
    assert(!memcmp(result,"ok",2) && sim.reads == reads);
    assert(!vfs_close(f) && !vfs_unlink("/mnt/cache"));
    puts("FAT32 cache passed: eviction, 100 rereads without device I/O and write-through");
}

static void exercise_names(void) {
    // Force a long entry set to span two non-adjacent directory clusters.
    VfsFile *f, *other;
    assert(!vfs_mkdir("/mnt/lfn"));
    char path[64];
    for (int i = 0; i < 13; ++i) {
        snprintf(path,sizeof(path),"/mnt/lfn/f%d",i);
        assert(!vfs_open(path,CREATE,&f) && !vfs_close(f));
    }
    assert(!vfs_mkdir("/mnt/gap"));
    const char* a = "/mnt/lfn/long filename one.txt";
    const char* b = "/mnt/lfn/long filename two.txt";
    assert(!vfs_open(a,CREATE,&f));
    assert(vfs_open("/mnt/lfn/LONG Filename ONE.txt",CREATE,&other) == VFS_ERR_EXIST);
    assert(vfs_unlink("/mnt/lfn/LONGFI~1.TXT") == VFS_ERR_BUSY);
    assert(vfs_write(f,"ok",2) == 2 && !vfs_close(f));
    assert(!vfs_open(b,CREATE,&f) && !vfs_close(f));
    VfsStat st;
    assert(!vfs_stat("/mnt/lfn/LONGFI~1.TXT",&st) && st.size == 2);
    assert(!vfs_stat("/mnt/lfn/LONGFI~2.TXT",&st) && !st.size);
    assert(!vfs_open("/mnt/lfn",VFS_O_RDONLY,&f));
    VfsDirent dent;
    for (int i = 0; i < 14; ++i) assert(vfs_readdir(f,&dent) == 1);
    assert(!strcmp(dent.name,"long filename one.txt") && !vfs_close(f));
    assert(vfs_rename_file(a,b) == VFS_ERR_EXIST);
    assert(!vfs_rename_file(a,"/mnt/lfn/renamed sample.txt"));
    assert(!vfs_rename_file("/mnt/lfn/renamed sample.txt","/mnt/moved filename.txt"));
    assert(!vfs_rename_file("/mnt/moved filename.txt","/mnt/s.txt"));
    assert(!vfs_stat("/mnt/s.txt",&st) && st.size == 2);
    assert(!vfs_unlink("/mnt/s.txt") && !vfs_unlink(b));
    // Include exact multiples of 13, the longest component and slot reuse.
    for (unsigned n = 9; n <= 63; ++n) {
        char maxname[80] = "/mnt/lfn/";
        memset(maxname+9,'a',n);
        assert(!vfs_open(maxname,CREATE,&f) && !vfs_close(f));
        assert(!vfs_stat(maxname,&st) && !vfs_unlink(maxname));
    }
    for (int i = 0; i < 13; ++i) {
        snprintf(path,sizeof(path),"/mnt/lfn/f%d",i);
        assert(!vfs_unlink(path));
    }
    assert(!vfs_unlink("/mnt/lfn") && !vfs_unlink("/mnt/gap"));
    puts("FAT32 long names, fragmented directories, alias collisions and moves passed");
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
    assert(vfs_mkdir(DIR "/toolong99") == VFS_ERR_NAMETOOLONG);
    assert(vfs_open(DIR "/bad?.txt",CREATE,&f) == VFS_ERR_INVAL);
    assert(vfs_open(DIR "/trailing.",CREATE,&f) == VFS_ERR_INVAL);
    assert(vfs_open(DIR "/trailing ",CREATE,&f) == VFS_ERR_INVAL);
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

static void save_image(const char* path) {
    FILE* file = fopen(path,"r+b");
    assert(file && fwrite(sim.image,1,sizeof(sim.image),file) == sizeof(sim.image));
    assert(!fclose(file));
}

static void home_test(const char* path, const char* mode, int ro) {
    VfsFile* f;
    SysFsInfo info;
    VfsStat st;
    if (!strcmp(mode,"home-invalid") || !strcmp(mode,"home-ambiguous") ||
        !strcmp(mode,"home-degraded") || !strcmp(mode,"home-foreign")) {
        int rc = vfs_mount_home();
        if (!strcmp(mode,"home-invalid")) assert(rc == VFS_ERR_INVAL);
        else if (!strcmp(mode,"home-ambiguous")) assert(rc == VFS_ERR_BUSY);
        else assert(rc == 0 && !block_volume("vda1")->ops->write);
        assert(vfs_stat("/home",&st) == VFS_ERR_NOENT && !sim.writes);
        assert(!vfs_fsinfo(0,&info));
        return;
    }
    assert(vfs_mount_home() == 1 && vfs_fsinfo(0,&info) == 1);
    assert(info.read_only == (unsigned)ro && !strcmp(info.path,"/home"));
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_BUSY);
    if (!strcmp(mode,"home-corrupt")) {
        assert(vfs_stat("/home/My first note.txt",&st) == VFS_ERR_NOENT);
        assert(!vfs_stat("/home/MYFIRS~1.TXT",&st));
        assert(vfs_unlink("/home/MYFIRS~1.TXT") == VFS_ERR_ACCESS && !sim.writes);
        assert(!vfs_umount("/home"));
        return;
    }
    if (!ro) {
        assert(!vfs_open("/home/My first note.txt",CREATE,&f));
        assert(vfs_write(f,message,sizeof(message)-1) == sizeof(message)-1);
        assert(!vfs_close(f) && !vfs_sync());
    } else {
        char buf[64];
        assert(!vfs_open("/home/My first note.txt",VFS_O_RDONLY,&f));
        assert(vfs_read(f,buf,sizeof(buf)) == sizeof(message)-1);
        assert(!memcmp(buf,message,sizeof(message)-1) && !vfs_close(f));
        assert(vfs_unlink("/home/My first note.txt") == VFS_ERR_ACCESS && !sim.writes);
    }
    assert(!vfs_umount("/home"));
    if (!ro) save_image(path);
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

static void root_test(const char* path, const char* mode, int ro) {
    VfsStat st;
    VfsFile* f;
    SysFsInfo info;
    if (!strcmp(mode,"root-degraded")) sim.image[1024] ^= 1;
    if (!strcmp(mode,"root-ambiguous")) disks = 2;
    if (!strcmp(mode,"root-invalid")) sim.image[2048*512+13] = 3;
    if (!strcmp(mode,"root-partial")) {
        UINT8* entry = sim.image+(2048+32+1120)*512+32;
        memcpy(entry,"KEEP    TXT",11);
        entry[11] = 32;
    }
    int ready = system_mount();
    if (strcmp(mode,"root-write") && strcmp(mode,"root-read") && strcmp(mode,"root-reuse")) {
        assert(!sim.writes);
        int partial = !strcmp(mode,"root-partial") || !strcmp(mode,"root-fresh-ro");
        assert(ready == !partial);
        if (ready) assert(!vfs_stat("/bin/sh",&st) && !vfs_stat("/sbin/init",&st));
        if (!strcmp(mode,"root-partial")) {
            assert(!vfs_stat("/keep.txt",&st) && !vfs_stat("/JOS.NEW",&st));
        } else if (strcmp(mode,"root-fresh-ro")) {
            assert(!vfs_fsinfo(0,&info) && !vfs_stat("/dev",&st));
        }
        return;
    }
    assert(ready && vfs_fsinfo(0,&info) == 1 && !strcmp(info.path,"/"));
    assert(info.read_only == (unsigned)ro);
    assert(vfs_stat("/JOS.NEW",&st) == VFS_ERR_NOENT);
    assert(!vfs_stat("/sbin/init",&st) && st.size == sizeof(program)-1);
    assert(vfs_umount("/") == VFS_ERR_ACCESS);
    assert(vfs_mount_fat(VOL,"/mnt",0) == VFS_ERR_BUSY);
    assert(vfs_unlink("/DeV") == VFS_ERR_BUSY);
    assert(vfs_stat("/tmp/test",&st) == VFS_ERR_NOENT);
    assert(!vfs_open("/TMP/test",CREATE,&f));
    vfs_close(f);
    assert(!vfs_stat("/tmp/test",&st));
    if (!strcmp(mode,"root-write")) {
        assert(!vfs_open("/home/note",CREATE,&f));
        assert(vfs_write(f,message,sizeof(message)-1) == sizeof(message)-1);
        vfs_close(f);
    }
    assert(!vfs_stat("/HOME/NOTE",&st) && st.size == sizeof(message)-1);
    assert(!vfs_sync());
    if (!strcmp(mode,"root-write")) save_image(path);
    else assert(!sim.writes);
}

int main(int argc, char** argv) {
    assert(argc == 3);
    int ro = !strcmp(argv[2],"read") || !strcmp(argv[2],"home-read") ||
             !strcmp(argv[2],"root-read") || !strcmp(argv[2],"root-fresh-ro");
    load_model(&sim,argv[1]);
    sim.phys = 0x123450000ULL;
    sim.dma = pages;
    if (ro) sim.features |= 32;
    VirtioPort port = {&sim,model_get,model_put,0};
    assert(!virtio_start(&disk,port,pages,sim.phys));
    device = (Device){.bus = BUS_PCI, .name = "virtio-blk", .virtio_type = 2, .block = &disk.block};
    strcpy(current.cwd,"/");
    if (!strncmp(argv[2],"root-",5)) {
        root_test(argv[1],argv[2],ro);
        return 0;
    }
    vfs_init();
    assert(!vfs_mount("/",tmpfs_create_root()) && !vfs_mkdir("/mnt"));
    assert(!vfs_mkdir("/other"));
    if (!strcmp(argv[2],"home-degraded")) sim.image[1024] ^= 1;
    if (!strcmp(argv[2],"home-invalid")) sim.image[2048*512+13] = 3;
    if (!strcmp(argv[2],"home-ambiguous")) disks = 2;
    if (!strcmp(argv[2],"home-corrupt")) sim.image[(2048+32+1120)*512+13] ^= 1;
    block_nodes_init();
    assert(!block_lookup("vda1")->ops->write);
    assert(!block_volume("vda") && block_volume("vda1"));
    if (!strncmp(argv[2],"home-",5)) {
        home_test(argv[1],argv[2],ro);
        return 0;
    }
    assert(!vfs_mount_home());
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
    if (!ro) {
        exercise_names();
        exercise_cache();
        exercise_files();
    } else read_only();
    assert(!vfs_umount("/mnt") && allocations == baseline);
    assert(!vfs_mount_fat(VOL,"/mnt",1));
    read_only();
    assert(!vfs_umount("/mnt") && allocations == baseline);
    if (ro) assert(!sim.writes);
    else {
        save_image(argv[1]);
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
