// Exercise ext2 through the same VirtIO queue and VFS as the FAT32 suite.
#define MODEL_SECTORS (2048+16384)
#include "fs_model.h"

static void read_files(unsigned bs, int fixture) {
    VfsFile* f;
    VfsStat st;
    SysFsInfo info;
    assert(vfs_fsinfo(0,&info) == 1 && info.read_only && info.kind == SYS_FS_EXT2);
    assert(info.bytes == 8388608 && info.free_bytes <= info.bytes);
    assert(!vfs_stat("/mnt/docs/Message.txt",&st) && st.size == 11);
    assert(vfs_stat("/mnt/docs/message.txt",&st) == VFS_ERR_NOENT);
    assert(!vfs_open("/mnt/docs",VFS_O_RDONLY,&f));
    VfsDirent entry;
    assert(vfs_readdir(f,&entry) == 1 && !strcmp(entry.name,"Message.txt"));
    assert(vfs_readdir(f,&entry) == 0);
    assert(!vfs_seek(f,0,VFS_SEEK_SET,0) && vfs_readdir(f,&entry) == 1);
    assert(vfs_umount("/mnt") == VFS_ERR_BUSY);
    assert(!vfs_close(f));
    char text[16];
    assert(!vfs_open("/mnt/docs/Message.txt",VFS_O_RDONLY,&f));
    assert(vfs_read(f,text,sizeof(text)) == 11 && !memcmp(text,"hello ext2\n",11));
    assert(!vfs_read(f,text,1));
    UINT32 reads = sim.reads;
    for (unsigned i = 0; i < 100; ++i) {
        assert(!vfs_seek(f,0,VFS_SEEK_SET,0));
        assert(vfs_read(f,text,11) == 11 && !memcmp(text,"hello ext2\n",11));
    }
    assert(sim.reads == reads && !vfs_close(f));

    assert(!vfs_open("/mnt/large.bin",VFS_O_RDONLY,&f));
    unsigned char buf[761];
    unsigned total = 0;
    for (;;) {
        long n = vfs_read(f,buf,sizeof(buf));
        assert(n >= 0);
        if (!n) break;
        for (long i = 0; i < n; ++i, ++total)
            assert(buf[i] == (unsigned char)(total*13+total/bs));
    }
    assert(total == 15*bs+31);
    assert(!vfs_seek(f,12*bs-2,VFS_SEEK_SET,0) && vfs_read(f,buf,4) == 4);
    assert(!vfs_close(f));
    if (fixture) {
        assert(!vfs_open("/mnt/sparse",VFS_O_RDONLY,&f));
        UINT64 width = bs/4;
        UINT64 second = (12+width)*bs, third = second+width*width*bs;
        assert(!vfs_seek(f,(long)second-1,VFS_SEEK_SET,0));
        assert(vfs_read(f,buf,2) == 2 && !buf[0] && buf[1] == 'D');
        assert(!vfs_seek(f,(long)third-1,VFS_SEEK_SET,0));
        assert(vfs_read(f,buf,2) == 2 && !buf[0] && buf[1] == 'T');
        assert(!vfs_close(f));
        assert(vfs_open("/mnt/link",VFS_O_RDONLY,&f) == VFS_ERR_NOSYS);
    }
    assert(vfs_open("/mnt/large.bin",VFS_O_WRONLY,&f) == VFS_ERR_ACCESS);
    assert(vfs_open("/mnt/new",VFS_O_WRONLY|VFS_O_CREAT,&f) == VFS_ERR_ACCESS);
    assert(vfs_mkdir("/mnt/new") == VFS_ERR_ACCESS);
    assert(vfs_unlink("/mnt/docs/Message.txt") == VFS_ERR_ACCESS);
    assert(vfs_rename_file("/mnt/large.bin","/mnt/moved") == VFS_ERR_ACCESS);
    assert(!vfs_chdir("/mnt/docs") && vfs_umount("/mnt") == VFS_ERR_BUSY);
    assert(!vfs_chdir("/") && !vfs_sync());
}

int main(int argc, char** argv) {
    assert(argc == 4);
    unsigned bs = (unsigned)atoi(argv[2]);
    int fixture = !strcmp(argv[3],"fixture");
    start_disk(argv[1],!fixture);
    vfs_init();
    assert(!vfs_mount("/",tmpfs_create_root()) && !vfs_mkdir("/mnt"));
    block_nodes_init();
    unsigned base = allocations;
    assert(!vfs_mount_disk(VOL,"/mnt",0));
    read_files(bs,fixture);
    assert(!vfs_umount("/mnt") && allocations == base && !sim.writes);
    if (!fixture) return 0;

    // Damage one field at a time. Never pass stale metadata across mounts.
    UINT8* raw = sim.image+2048*512;
    UINT8* sb = raw+1024;
    unsigned first = bs == 1024, gdt = (first+1)*bs;
    unsigned bad[] = {56,58,24,32,40,88,92,96,100};
    for (unsigned i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
        UINT8 saved = sb[bad[i]];
        sb[bad[i]] = 0xff;
        assert(vfs_mount_disk(VOL,"/mnt",0) < 0 && allocations == base);
        sb[bad[i]] = saved;
    }
    UINT8 saved = raw[gdt+8];
    raw[gdt+8] = 0;
    assert(vfs_mount_disk(VOL,"/mnt",0) == VFS_ERR_IO && allocations == base);
    raw[gdt+8] = saved;
    assert(!vfs_mount_disk(VOL,"/mnt",1));
    UINT8* dir = raw+32*bs;
    saved = dir[4];
    dir[4] = 0;
    VfsStat st;
    assert(vfs_stat("/mnt/large.bin",&st) == VFS_ERR_IO);
    // A remount must discard the previous directory and bitmap cache.
    assert(!vfs_umount("/mnt") && allocations == base);
    dir[4] = saved;
    assert(!vfs_mount_disk(VOL,"/mnt",1));
    VfsFile* f;
    assert(!vfs_open("/mnt/large.bin",VFS_O_RDONLY,&f));
    assert(!vfs_seek(f,12*bs,VFS_SEEK_SET,0));
    UINT32 bad_block = 0xffffffff;
    memcpy(raw+36*bs,&bad_block,4);
    assert(vfs_read(f,&saved,1) == VFS_ERR_IO);
    assert(!vfs_close(f) && !vfs_umount("/mnt") && !sim.writes && allocations == base);
    return 0;
}
