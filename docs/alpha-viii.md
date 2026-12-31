# Roadmap to Alpha VIII

**Goal** — Boot jOS, import a document from a Linux disk, edit and process
it in user space, and reopen the saved result after an upgrade. Run the
same scenario on x86-64, AArch64 and RV64. Keep jShell available if the
installed shell fails.

This is a proposed sequence. The [Alpha VII guide](alpha-vii.md) and
[ABI table](architecture.md) describe what works today.

## Milestones

| Version | Deliverable | How to tell it is ready |
| --- | --- | --- |
| VII.0 | Stabilize the persistent system and three CPU ports | A clean checkout passes `make check`, `make check-riscv-fp` and both UEFI builds. Record separate firmware boot results. Reboot a copy of an older disk and verify the original remains unchanged. |
| VII.1 | Upgrade installed programs with rollback | Record architecture, FP profile and program versions. Stage a matching set of `/bin` and `/sbin` on a new image. A failed upgrade leaves the old disk bootable. Preserve `/home`, `/etc` and user-created files byte for byte. |
| VII.2 | Make storage failures reproducible | Inject failures during extension, truncation, directory moves, disk-full handling and sync. Remount each result. Require either verified data or an explicit recovery diagnostic. Keep [offline recovery](fat32.md#offline-recovery) conservative. |
| VII.3 | Strengthen process and descriptor lifetimes | Stress-test orphan cleanup, exercise interrupted pipe I/O and release descriptors, address spaces and floating-point state on every exit path. Repeat 1,000 spawn, pipe and exit cycles and compare free pages, open files and live tasks after warm-up. |
| VII.4 | Expand the native C and Linux interfaces | Add directory-relative opens, translate regular-file metadata and verify jLibC directory iteration on FAT32 and ext2. Compare a static test program's output and errors on Linux and jOS. Keep existing native binaries in the regression suite. |
| VII.5 | Make the terminal useful for daily file work | Separate terminal line editing from the shell. Add a small user-space editor, script execution and file utilities. Run the same script interactively and from disk. Verify exit codes, redirection, Ctrl+C and long filenames. |
| VIII.0 | Integrate and document the complete workflow | Pass the acceptance scenario below with a fresh disk and an upgraded copy on every CPU. Publish build instructions, supported profiles, known limitations and recovery steps with the release. |

## Storage and compatibility work in parallel

- **ext2** — Keep ordinary mounts read-only. Develop writes behind an explicit experimental option on disposable images. Start with writes inside existing files, then implement allocation, truncation and directory changes. After clean unmounts compare file bytes and run `e2fsck -fn`. Test interrupted writes before making any writable mode a default.
- **Linux** — Prioritize small static command-line programs. Add tests for each translated error and flag. Plan memory mapping and TLS before attempting a dynamic loader.
- **Windows** — Add file handles, seeking and file size to the console runtime. Test handle cleanup and redirected input on x86-64 and AArch64. Keep a negative test for unsupported images on RV64.
- **macOS, iOS and Android** — Inspect Mach-O segments, IPA metadata and Android manifests in user space. Keep parsing independent from execution. Reject unsupported binaries without starting a native task.
- **Drivers** — Prototype VirtIO networking on the existing PCI and MMIO transports after storage and task cleanup stabilize. Verify packet transfer between isolated guests before building network services.

## Alpha VIII acceptance scenario

1. Boot a fresh FAT32 root and attach a second, read-only ext2 disk. Record the CPU, selected floating-point profile and mounted volumes.
2. Copy a text document and a binary fixture into a directory containing spaces. Edit the document, run a script through a pipeline, redirect its output and sync.
3. Restart with the same root. Compare the binary byte for byte, the text against the expected result and the source disk against its initial image.
4. Upgrade a copy of the root. Check the installed program versions and repeat the comparisons. Simulate an interrupted upgrade and boot the previous image.
5. Break the installed shell on a disposable copy. Start the embedded shell from jShell, read the saved file and return to recovery. Repeat the test with the root write-protected.

## First implementation task

Start with an inventory of installed programs. Extend the installer in
[system.c](../src/kernel/fs/system.c) to record its selection on a fresh
volume. Add a read-only comparison command for a running kernel and its
disk. Test a matching installation, an older disk without a manifest,
a missing shell and a mismatched CPU profile before adding any replacement
operation.
