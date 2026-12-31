# FAT32 system volumes

## Persistent system disk

The [normal run targets](../README.md#alpha-vii-development) use a separate
VirtIO disk as `/`. The boot image contains the bootloader and kernel.
[The image tool](../tools/root_image.py) uses exclusive creation, checks
existing disks and never formats them. If validation fails, the VM starts
without that disk. The kernel starts init and the user shell in RAM.
This temporary session loses all changes on reboot.

The kernel requires exactly one dedicated GPT partition named `jOS Root`.
A new image contains only an empty `JOS.NEW` file. The installer creates
the directories and programs, flushes them, removes the marker and syncs
again. A marker alongside other files indicates a partial setup. The kernel
leaves those files in place and enters recovery. With no marker, the kernel
tries the existing `/sbin/init`. A missing init or shell leads to jShell.

A healthy installed system also works on a read-only disk. The shell
starts at `/` and `cd` takes it to `/home`. `/tmp`, `/dev` and `/proc` are separate
RAM, device and diagnostic mounts. The root cannot be unmounted. Use `df` to check
the volume and access mode, then `sync` before closing QEMU.

Each architecture and build profile gets a separate default image. Use a
fresh `ROOT_IMAGE` when switching to an incompatible CPU or testing new
user binaries. Stop QEMU before moving or backing up an image. The test
suite still exercises the older automatic `jOS Home` mount in a RAM-based
debug guest.

## Commands

| Command | Behavior |
| --- | --- |
| `mount /dev/vda1 /mnt` | Mount an additional FAT32 or [ext2](storage.md#read-an-ext2-volume) partition on an empty directory. Use the actual device name, which may be `/dev/vdb1`. |
| `mount -r /dev/vda1 /mnt` | Request a read-only mount even on a writable test disk. |
| `df` or `mount` | List mounted disk partitions, formats, paths, access modes and space in KiB. |
| `sync` | Wait for writes and update the free-cluster hints in valid FSInfo sectors. |
| `umount /mnt` | Sync and detach a mount. Close files and leave the directory first. |

Both the user shell and recovery jShell understand these commands. In jShell
use absolute paths. For ordinary file operations, use the user shell.
`cd`, `ls`, `mkdir`, `touch`, `cat`, `cp`, `mv`, `rm`, `rmdir` and output
redirection work through the VFS. Copy a program with `cp /bin/echo /mnt/run`
and launch it with `/mnt/run from-disk`. The existing executable loader
still enforces the CPU and ABI requirements.

## Test media and durability

Before reuse, the generator checks the file type, size, GPT region, boot
sectors and FAT mirrors. The image is outside `build/` and survives
`make clean`. Use one VM at a time. This preview has no user isolation
for mount operations. Keep backups and use only disposable images.

Writable FAT32 mounts require the dedicated jOS disk layout with
both GPT copies, a single unflagged entry with the dedicated type in slot 1,
75,776 disk sectors, an extent of sectors 2,048 through 73,727 and a writable
backend with flush. The raw partition node remains read-only. Other supported
partitions mount read-only. The older [raw sector test](storage.md) uses a
different disk and a two-sector scratch partition that cannot be mounted.

Each mount has a two-way cache with 16 sets of two 512-byte sectors
(16 KiB of payload). It stores file and directory bytes, with separate
storage for the in-memory FAT. Cache entries are updated only after
successful writes. Reserved sectors and FAT mirrors bypass this cache.
Unmounting releases it, and I/O failure blocks further reads, including hits.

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
  in RAM. Contiguous allocations are initialized and mirrored in runs
  within a FAT sector before being attached to the live chain. Mounting scans reachable directories and checks cluster ownership.
- Files and directories can have up to 63 printable ASCII characters per component.
  Names with spaces must be quoted in the shell. Trailing dots, trailing
  spaces and FAT-reserved characters are rejected. Long names have a short
  alias, e.g. `My first note.txt` also opens as `MYFIRS~1.TXT`. Lookup
  ignores ASCII case. The directory listing shows a single spelling.
  Invalid or unsupported long records fall back to their short name and
  cannot be removed or renamed through that alias.
- Mixed-case names such as `ReadMe.TxT` use VFAT records even when they
  fit in 8.3. Long directory names reserve a short alias for collision
  checks. Use the displayed name to traverse or remove such directories.
  This keeps one path for mount and current-directory checks. Timestamps
  use the FAT epoch until an RTC is available.
- Regular files support seek, zero-filled gaps, append, truncate, removal
  and moves within one volume without overwriting an existing file.
  Open entries cannot be removed or moved. Directories must be empty to
  remove them. A live working directory or open handle prevents unmount.
- The [shared ABI](../src/include/syscall_abi.h) defines `SYS_MOUNT`,
  `SYS_UMOUNT`, `SYS_SYNC` and `SYS_FSINFO`. `SYS_ERR_NOSPC` maps to
  `ENOSPC` in jLibC and the Linux adapter.

## Offline recovery

Stop QEMU before inspecting a disk. Keep the original file. The
[checker](../tools/check_root.py) accepts only the 37 MiB jOS Root image
created by [root_image.py](../tools/root_image.py).

```sh
python3 tools/check_root.py jos-root-x86_64-hard.img
python3 tools/check_root.py jos-root-x86_64-hard.img --recover-to jos-root-recovered.img
make run ROOT_IMAGE=jos-root-recovered.img
```

Inspection returns 0 for consistent allocation, 1 for recoverable issues
and 2 for an unsupported layout, ambiguous damage or an I/O error. The
checker walks directories iteratively, compares both FAT copies for all
live chains and checks lengths, ownership, parent links and FSInfo.
Recovery frees unreachable allocations and refreshes the free-space hints
in a new image. An existing output path is refused.

This is useful after an interrupted allocation. The checker cannot
restore lost payload bytes, resolve conflicting live links, repair a
partial installation or guarantee a consistent rename after power loss.
Keep a backup even when the allocation check succeeds.

## Verification

`make check-fat32` runs host processes against temporary images. The
test uses the actual VirtIO split queue with a modeled controller, the GPT
reader, block views, VFS and FAT32 driver. A separate Python reader compares
data, directory entries, cluster ownership, mirrored FATs, FSInfo and disk
boundaries. The suite checks the first installation and read-only reboot, RAM overlays,
eviction, write-through, repeated reads,
long names crossing fragmented directory clusters, malformed checksums,
alias collisions and boot selection with multiple or damaged disks.
Negative tests include a failed second FAT write, a degraded GPT,
a full-volume request, a cyclic chain and a file sharing the root cluster.

`make check-fat32-qemu` runs the host test and four QEMU sessions each on
x86-64 BIOS, AArch64 virt and RV64 virt. The first boot creates files and
copies an ELF onto the volume. The second attaches the same disk read-only
and reruns the saved program. The harness compares the executable with the
built ELF and checks the whole image for changes during the read-only run.
The second pair tests automatic home mounting, shell expansion and reading a
long file name after a restart with the disk write-protected.
`make check-system` boots normal guests, verifies every installed ELF against
the build, checks persistence and a read-only restart, and tests recovery
with a missing shell or init. `make check` includes both suites.

[Microsoft FAT on-disk format](https://www.pcjs.org/documents/papers/microsoft/MS_FAT_OVERVIEW_103-2000-12-06.pdf)
