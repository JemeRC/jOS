# FAT32 in Alpha VI.2

The persistent filesystem lives on a separate VirtIO partition. The kernel
still boots into tmpfs and installs its bundled programs there. Each boot
starts with an empty `/mnt` directory. See the [first-boot example](../README.md#alpha-vi2-fat32-preview).

## Commands

| Command | Behavior |
| --- | --- |
| `mount /dev/vda1 /mnt` | Mount a FAT32 partition on an empty tmpfs directory. |
| `mount -r /dev/vda1 /mnt` | Request a read-only mount even on a writable test disk. |
| `df` or `mount` | List FAT32 partitions, mount paths, access modes and free and total data space in KiB. |
| `sync` | Wait for writes and update the free-cluster hints in valid FSInfo sectors. |
| `umount /mnt` | Sync and detach a mount. Close files and leave the directory first. |

Both the user shell and recovery jShell understand these commands. In jShell
use absolute paths. For ordinary file operations, use the user shell.
`cd`, `ls`, `mkdir`, `touch`, `cat`, `cp`, `mv`, `rm`, `rmdir` and output
redirection work through the VFS. Copy a program with `cp /bin/echo /mnt/run`
and launch it with `/mnt/run from-disk`. The existing executable loader
still enforces the CPU and ABI requirements.

## Test media and durability

`make run-fat32` creates `jos-fat32.img` exclusively on the first run. Before
reuse, the generator checks the file type, size, GPT region, boot sectors and
FAT mirrors. The image is outside `build/` and survives `make clean`. Stop
QEMU before copying the file or moving it aside to start fresh. Use one VM
at a time. This preview has no user isolation for mount operations. Use only
disposable images.

Only the test image's partition has a writable filesystem handle. It requires
both GPT copies, a single unflagged entry with the dedicated type in slot 1,
75,776 disk sectors, an extent of sectors 2,048 through 73,727 and a writable
backend with flush. The raw partition node remains read-only. Other supported
partitions mount read-only. The older [raw sector test](storage.md) uses a
different disk and a two-sector scratch partition that cannot be mounted.

Writes go through the shared storage mutex. The VirtIO driver flushes each
write. The FAT driver serializes file changes per volume, writes both FAT
copies when present, initializes new clusters before linking them, and
publishes shorter file lengths before releasing clusters. A device error
stops access to the affected volume. In this case `umount` reports an I/O
error and detaches the failed volume once all handles close.

FAT32 has no journal here. A reset during a write or a move between directories
can leave lost clusters or inconsistent metadata. After a failure preserve
the image and inspect it offline. Mount validation detects differing FAT
mirrors, short chains, cycles and shared clusters. It does not repair media.

## Scope

- 512-byte sectors, one or two mirrored FATs, power-of-two cluster sizes
  through 64 KiB, and 65,525 to 1,048,576 data clusters. The FAT is cached
  in RAM. Mounting scans reachable directories and checks cluster ownership.
- Short ASCII names with up to eight base characters and three extension
  characters. Lookup ignores ASCII case. A mixed-case component displays
  in uppercase. Existing long names are accessible by their short aliases.
  Creating long names and deleting or moving entries with long-name records
  are unsupported. Timestamps use the FAT epoch until an RTC is available.
- Regular files support seek, zero-filled gaps, append, truncate, removal
  and moves within one volume without overwriting an existing file.
  Open entries cannot be removed or moved. Directories must be empty to
  remove them. A live working directory or open handle prevents unmount.
- The [shared ABI](../src/include/syscall_abi.h) defines `SYS_MOUNT`,
  `SYS_UMOUNT`, `SYS_SYNC` and `SYS_FSINFO`. `SYS_ERR_NOSPC` maps to
  `ENOSPC` in jLibC and the Linux adapter.

## Verification

`make check-fat32` runs two host processes against one temporary image. The
test uses the actual VirtIO split queue with a modeled controller, the GPT
reader, block views, VFS and FAT32 driver. A separate Python reader compares
data, directory entries, cluster ownership, mirrored FATs, FSInfo and disk
boundaries. Negative tests include a failed second FAT write, a degraded GPT,
a full-volume request, a cyclic chain and a file sharing the root cluster.

`make check-fat32-qemu` runs the host test and two QEMU sessions each on
x86-64 BIOS, AArch64 virt and RV64 virt. The first boot creates files and
copies an ELF onto the volume. The second attaches the same disk read-only
and reruns the saved program. The harness compares the executable with the
built ELF and checks the whole image for changes during the read-only run.
`make check-architectures` includes this suite.

[Microsoft FAT on-disk format](https://www.pcjs.org/documents/papers/microsoft/MS_FAT_OVERVIEW_103-2000-12-06.pdf)
