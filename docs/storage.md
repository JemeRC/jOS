# Block storage and partition views

## What persists

`make run-storage` starts x86-64 BIOS with an IDE boot image in snapshot mode and a separate, persistent 2 MiB VirtIO test image, `jos-scratch.img`. The image is ignored by Git and lives outside `build/` so `make clean` preserves it. The [image generator](../tests/storage_image.py) uses exclusive creation. Before reuse, it checks that the file is a regular, non-symlink image and matches the fixture outside its two writable sectors. Move it aside while QEMU is stopped to start fresh. Use one VM at a time.

| Path | Semantics |
| --- | --- |
| `/dev/ram0` | 16 KiB RAM disk, cleared on every boot |
| `/dev/vda` through `/dev/vdd` | Whole disks, read-only through devfs |
| `/dev/vda1`, `/dev/vda2` and similar | Bounded partition views. Partition numbers follow table slots and can have gaps. |
| `/dev/devices` and `/dev/kmsg` | Driver bindings, capacity and partition diagnostics |
| `/` | Volatile tmpfs. Use [the FAT32 demo](fat32.md) for persistent files under a mount point. |

`cat /dev/kmsg` reports `scratch-rw` only for a writable test partition. The exception requires two consistent GPT copies, a single entry in slot 1 with the fixture's dedicated type GUID and zero attributes, a 4096-sector disk, an extent of sectors 2048–2049 and a writable backend supporting flush. Other partitions stay read-only. This demo has no user authentication. Use only disposable QEMU images on this preview. A kernel that can read raw disks can expose their contents to any process.

`>` starts writing at offset zero and keeps the fixed extent. `>>` is rejected. An open file description has a seekable byte position shared across duplicate descriptors. An end-of-device read returns EOF. A write beyond the extent fails. As with other I/O, later sector errors can cause short transfers. A storage mutex serializes read-modify-write cycles across different opens and partition aliases. The application ABI keeps the existing device node type. `SYS_ERR_IO` reports backend failure.

## From probe to completion

1. [Driver registration](../src/kernel/drivers/virtio/blk.c) binds discovered VirtIO device type 2. x86-64 uses modern [PCI capabilities](../src/kernel/arch/x86_64/virtio_pci.c) on firmware-configured memory BARs, including modern capabilities of transitional devices. Legacy-only PCI port I/O is unsupported. Direct-boot AArch64 and RV64 use the known QEMU virt MMIO windows. MMIO version 2 is the QEMU test target. The version 1 path has host-model coverage. AArch64 UEFI transport discovery is still pending.
2. The [split queue](../src/kernel/drivers/virtio/queue.c) negotiates features, programs queue zero and reads capacity in 512-byte sectors. Each disk uses three contiguous physical pages for eight descriptors, available and used rings, a request header, a sector buffer and a status byte. No userspace pointer is given to the device.
3. Completion is polled with a clock timeout and an independent iteration limit. A timeout or invalid completion takes the disk offline. A failed reset keeps its DMA pages reserved. Writes request a flush before reporting success. This implementation targets coherent QEMU guests with identity DMA addressing, one CPU, one outstanding request and fixed capacity. Hotplug, IOMMUs, native hardware support and interrupt-driven completion remain open.
4. The [partition reader](../src/kernel/drivers/block/partition.c) checks MBR signatures, ranges and overlaps. It accepts primary partitions and rejects hybrid and extended layouts. A protective MBR selects GPT. The parser verifies header and array CRC32 values, ranges and partition identifiers. It can recover from one invalid GPT copy in read-only mode. Two conflicting valid copies suppress partition publication. The parser accepts up to 128 entries of 128, 256 or 512 bytes, with up to 16 populated slots. Unsupported tables leave only the raw read-only view.
5. [Block nodes](../src/kernel/fs/block_nodes.c) are published once at devfs initialization. Inspect `ls /dev` and `cat /dev/kmsg` to see which disks and partitions were found.

## Tests

- `make check-storage` uses Python 3, a C11 host compiler and a disposable fixture. Checks include 16-bit ring wrap, timeouts, missing features, bad completions, MBR overlaps, damaged GPT copies, partition boundaries and partial-sector updates.
- `make check-shell` runs the x86-64 BIOS serial suite. `make check-architectures` adds direct-boot AArch64 and RV64. The [serial harness](../tests/shell_smoke.py) boots each guest with a fresh image, writes a 15-byte message, checks all image bytes on the host, then reboots with the same image read-only. It verifies the saved message, the second sector and write refusal before comparing the image again.
- `make check-fat32` uses a separate GPT partition and checks that names, sizes, data and free space survive a restart. This partition is always read-only through raw devfs.

## Specifications

- [OASIS VirtIO 1.2, split queues, transports and block devices](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)
- [UEFI 2.11, MBR and GPT disk layouts](https://uefi.org/specs/UEFI/2.11/05_GUID_Partition_Table_Format.html)
