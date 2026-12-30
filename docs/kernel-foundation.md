# Alpha VI.0 kernel foundation

## Inspect a boot

Run `cat /dev/devices` and `cat /dev/kmsg` in the user shell. Use `exit` to enter the kernel recovery shell. There, `devices` prints the registry and `dmesg [debug|info|warn|error|fatal]` selects a minimum severity. The deliberate user-mode fault test normally produces a warning.

[devfs](../src/kernel/fs/devfs.c) allocates a finite read-only snapshot on each lookup. File descriptors from separate opens have independent views. A duplicated descriptor shares its offset and view. Closing the final reference releases the allocation. Reopen to see new messages. These are diagnostic files specific to jOS, with no Linux streaming or polling semantics.

The [log](../src/kernel/lib/klog.c) holds the latest 64 records of up to 191 bytes each, including the newline. Each record has a monotonic timestamp in milliseconds, zero until the timer starts. Local IRQ masking serializes publication on one CPU. Debug output normally stays in the ring. `klog_set_level` changes console and serial filtering independently of the stored records. Use `klog_info("module", "count=%u", n)` for a retained event. Interactive output through `kprintf` bypasses the ring. Fatal severity alone does not stop the CPU.

On panic, the [reporter](../src/kernel/lib/panic.c) prints the CPU, current task if available, up to 12 kernel return addresses and the last eight records. `PANIC` includes source location. Exception handlers retain their register dumps. Frames must be aligned, ascend within the active kernel stack and return to kernel text. Early boot, alternate exception stacks and assembly boundaries may truncate the trace. To resolve a return address, use the matching unstripped ELF, for example `llvm-addr2line -f -e build/KRNL64.ELF ADDRESS`.

## Device and driver lifetime

[drivers_init](../src/kernel/drivers/core/init.c) runs once before scheduler startup. The [registry](../src/kernel/drivers/core/device.h) holds 96 devices and 16 drivers. Keep names, driver tables and associated data alive. Complete all mutations during single-threaded boot. Callbacks must not recursively change the registry.

1. Supply a descriptor with a stable bus address and register it with `device_register`. The registry takes a copy and rejects duplicate addresses and overlapping MMIO ranges.
2. Use `driver_register` with a match function and a probe returning zero on success. Devices and drivers can arrive in either order. The first successful match owns the device. A probe that fails must release any partial allocation. Its error is logged and a later driver may bind.
3. `driver_unregister` invokes the optional remove callback, clears the binding and retries the remaining drivers. The existing serial, framebuffer, input and timer paths still initialize separately.

| Boot path | Discovery scope |
| --- | --- |
| x86-64 BIOS and UEFI | PCI segment 0 through configuration ports, bus zero and configured bridges. Records multifunction IDs, class, interrupt line and raw BARs. PCIe functions are visible only through their conventional configuration space. No ECAM, bus reconfiguration or DMA enabling. |
| AArch64 and RV64 direct boot | QEMU virt transport windows from a v17-compatible device tree, limited to identity-translated buses. A missing tree selects the fixed board layout. An invalid supplied tree skips MMIO. Only aligned slots of the expected size are probed. |
| AArch64 UEFI | Skips the direct-boot MMIO layout. Firmware-based transport enumeration is pending. |
| ACPI handoff | Checks RSDP and a mapped RSDT or XSDT within an ACPI memory descriptor. Logs the root entry count. No AML interpreter or child-table enumeration. |

The [block API](../src/kernel/drivers/block/block.h) uses synchronous whole-block requests. Callers provide a starting block, count, buffer and its length in bytes. Zero-length, undersized and out-of-range requests fail before the backend callback. A missing write callback means read-only. The sole backend, `ram0`, is kernel-only and has 32 sectors of 512 bytes. The smoke test writes the last sector, checks its contents, rejects a request past the end and clears the storage.

VirtIO devices have identification metadata only. The next step is feature negotiation, queue setup, completion handling and read-only I/O against a disposable test image. A physical disk must never be used for the boot self-test.

## Integration checks and review findings

- `make check-foundation` exercises the real formatter, log, registry, RAM device, ACPI and FDT readers, PCI traversal and both MMIO layouts with modeled hardware. It checks refusal of incomplete firmware data and handling of failed driver probes.
- `make check-shell` runs the x86-64 BIOS suite. `make check-architectures` also covers AArch64 and RV64 direct boot. Each guest gets a separate temporary 1 MiB read-only VirtIO disk. The tests require the RAM driver and an unbound VirtIO block candidate. Normal runs without an attached disk may show zero candidates.
- `JOS_TEST_PANIC=1 make check-architectures` deliberately halts each disposable guest after the shell tests. The serial harness checks the task, source, trace and recent records before terminating QEMU. UEFI boot is a separate manual check.
- The scheduler now rejects a stack size that would wrap during 16-byte alignment. The join test exercises this boundary. Incomplete format modifiers stop cleanly. The VFS rejects write opens on files lacking a write operation before truncation. Boot checks cover snapshot offsets and heap recovery.
- Remaining work includes SMP synchronization for logs and the device registry, a user access policy for diagnostic data, and migration of legacy drivers. This preview keeps the existing single-CPU and shared-user model.

## Format references

- [ACPI system description tables](https://uefi.org/specs/ACPI/6.6/05_ACPI_Software_Programming_Model.html)
- [Flattened device tree format](https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html)
- [VirtIO device types and transports](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)
