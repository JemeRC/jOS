# Alpha VII development guide

Use [the boot instructions](../README.md#first-boot-in-qemu) with a new
`ROOT_IMAGE` to install the new shell and keep older disks intact. The
kernel leaves programs on an installed system alone between builds.

## Finding the right module

| Change | Entry point | Boundary |
| --- | --- | --- |
| Boot and CPU support | [kernel entry](../src/kernel/kernel.c), [arch](../src/kernel/arch) | Each CPU owns its traps, context switching, paging and kernel linker script. The scheduler calls shared architecture interfaces. |
| Process creation | [exec](../src/kernel/exec/exec.c) | Read one bounded VFS snapshot, select a profile, validate the executable, prepare the process stack and pass its ABI to the scheduler. |
| Application support | [compatibility registry](../src/kernel/compat/registry.c) | Register a CPU mask, loader and scope. The same registry supplies `/proc/compat`. A detector alone grants no execution support. |
| System calls | [native dispatch](../src/kernel/syscall/syscall.c), [Linux adapter](../src/kernel/compat/linux/syscalls.c) | Translate guest numbers, flags and errors before using common checked operations. Keep existing native structure sizes stable. |
| File handling | [VFS](../src/kernel/fs/vfs.c), [volumes](../src/kernel/fs/volume.c) | The VFS owns paths, mount points and descriptors. Each driver owns its disk format and file operations. |
| Diagnostics | [procfs](../src/kernel/fs/procfs.c), [devfs](../src/kernel/fs/devfs.c) | Add finite per-open views through the shared snapshot interface. Avoid entering the VFS again while filling one. |
| Build rules | [mk](../mk) | Source lists and linker scripts are in `kernel.mk`. Images, launch options, checks, help and toolchains have separate files. |

## Application scope

Each CPU still needs its own machine code. A format label from `file`
does not guarantee that the image is runnable. The [ABI guide](architecture.md)
lists the supported operations and the stack layout.

| Target | x86-64 | AArch64 | RV64 | Next useful step |
| --- | --- | --- | --- | --- |
| jOS | Static ELF64 | Static ELF64 | Static ELF64 | Preserve the native ABI across kernel upgrades. |
| Linux | Static subset | Static subset | Static subset | Test descriptor-relative paths, file metadata and memory mapping with small static programs. |
| Windows | PE32+ console subset | PE32+ console subset | Identification | Extend user-space console and file APIs with import tests. MSI is detected only. |
| macOS | Identification | Identification | Identification | Parse Mach-O segments and dependencies before considering a Darwin loader. |
| Android | Identification | Identification | Identification | Inspect manifest metadata in user space. Native ELF libraries and DEX bytecode need separate support. |
| iOS | Identification | Identification | Identification | Inspect IPA metadata and target architecture. Account for the required system frameworks. |

## Before tagging Alpha VII.0

The [roadmap to Alpha VIII](alpha-viii.md) describes the work after
stabilization. The [GitHub workflow](../.github/workflows/kernel.yml)
runs the host, QEMU and firmware boot checks for changes to master.

1. Run `make check-host` with e2fsprogs available. Confirm that the external ext2 images were exercised as well as the built-in fixtures.
2. Run `make check` for normal boots and debug serial tests on x86-64 BIOS, AArch64 virt and RV64 virt. Verify the [two-disk scenario](../tests/system_smoke.py), read-only restart and recovery into jShell.
3. Exercise `make check-riscv-fp` with the RV64 floating-point variants. Run `make check-uefi` to install through OVMF and AAVMF, verify the on-disk binaries and boot the same roots read-only via x86 BIOS and AArch64 virt.
4. Reboot a copy of a previous root volume and verify user data and installed programs. Test the updated shell on a fresh volume as well.

For storage, prioritize recovery after interrupted FAT32 writes and
upgrade testing. Keep ext2 read-only until allocation, changes to metadata
and recovery can be checked against independent tools on disposable images.
