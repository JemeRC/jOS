# jOS — Just an Operating System

## About

jOS is an Open-Source, Bare-Metal Operating System built for educating interested people in building their own Operating System "from scratch". The main purpose of this project is to demystify what is happening at the lowest level of programmable software and how it builds up to a usable interface for the average consumer.

The "j" in jOS stands for "just", meaning both "only an Operating System" (doing only what it is supposed to do) and "fair" (an open, accessible project where everyone has the right to learn and contribute).

The future vision of this project is to create a fully operational system that features:

[✓]   **Custom Bootloaders** for each architecture available

[...]   **Hybrid Kernel** that can manage memory and processes

[...]   **Hardware Drivers** specific to each architecture, alongside general drivers (USB, Network, Storage, GPU)

[...]   **Init System** for managing user-space services

[...]   **Login Manager & Security Ring** for authentication and isolating users

[...]   **Desktop Environment (DE)** providing a complete graphical user interface 

[...]   **Native General Purpose Applications** (File Manager, Terminal, Text Editor, Browser)

## Current Stage

Currently, the project features a unified build system and successfully boots on the following architectures:

*   **BIOS Legacy** - i386 (32-bit)
*   **BIOS Legacy** - x86_64 (64-bit)
*   **UEFI** - x86_64 (64-bit)
*   **UEFI** - ARM (AArch64)
*   **ARM Bare-Metal** - ARM (AArch64)
*   **RISC-V Bare-Metal** - RISC-V 64

With the foundational boot sequence and multi-architecture support complete, active development is now focused on building out the core kernel components. The upcoming version aims to introduce:

*   **Memory Management:** Implementing a Physical Memory Manager (PMM) and Virtual Memory Manager (VMM), including page tables and secure memory mapping.
*   **Interrupt & Exception Handling:** Setting up the necessary descriptor tables (e.g., IDT/GDT for x86, vector tables for ARM/RISC-V) to catch system exceptions and hardware interrupts.
*   **Hardware Drivers:** Essential input/output support, focusing initially on PS/2 & USB keyboard drivers, and expanding the display drivers for advanced framebuffer and font rendering.
*   **File System Support:** Creating a Virtual File System (VFS) abstraction and implementing FAT32 drivers to read/write files directly from the boot drive.
*   **ACPI & Device Discovery:** Parsing the Advanced Configuration and Power Interface tables to detect system hardware and manage basic power states.
*   **Basic Task Scheduling:** Introducing a simple timer-based scheduler to lay the groundwork for multitasking and process management.

## Project Structure

A brief overview of the project's architecture to help you navigate the codebase:

```text
jOS/
├── build/               # Compiled binaries, object files, and disk images (.img)
├── debug/               # Generated logs from QEMU debug sessions
├── src/
│   ├── boot/            # Architecture-specific bootloaders
│   │   ├── arm64/       # ARM64 (AArch64) bootloader and linker
│   │   ├── bios/        # Legacy BIOS bootloaders (i386 & x86_64)
│   │   ├── efi/         # Unified UEFI bootloader components
│   │   └── riscv64/     # RISC-V 64 bootloader and linker
│   ├── include/         # Core header files (bootinfo)
│   └── kernel/          # The core OS logic and architecture linker scripts
├── compile_flags.txt    # Compiler flags for language servers/IntelliSense
├── LICENCE              # The project's GPLv3 license
├── Makefile             # Unified build system commands
└── README.md            # You are here!
```
*(Note: This structure will evolve as more features are added.)*

## Prerequisites

To compile and run this operating system locally, you will need a Linux environment (or WSL on Windows) with the following tools installed:

**1. Build Tools & Emulation**
*   `make` (Build automation)
*   `qemu-system-x86`, `qemu-system-aarch64` `qemu-systeam-riscv64` (Virtual machine for testing)
*   `ovmf` and `qemu-efi-aarch64` (UEFI firmware for QEMU x86 and ARM)

**2. Image Creation & File System Tools**
*   `mtools` (Provides `mcopy`, `mmd` for FAT manipulation)
*   `dosfstools` (Provides `mkfs.fat` for disk formatting)

**3. Compilers & Assemblers**
*   `nasm` (Netwide Assembler for BIOS bootloaders)
*   `x86_64-w64-mingw32-gcc` (MinGW compiler for UEFI x86_64)
*   `i686-elf-gcc` and `x86_64-elf-gcc` (GCC Cross-Compilers to x86 bare-metal kernel)
*   `llvm` & `clang` (Provides `clang`, `ld.lld`, `llvm-objcopy` for ARM64 and RISC-V targets)
*   `aarch64-w64-mingw32-clang` (LLVM-MinGW for UEFI AArch64)

## Compiling and Running
A unified ```Makefile``` is provided to easily build, test and debug the OS across all supported architectures.

**Build Commands**
|   Command     |               Description                 |
|---------------|-------------------------------------------|
|`make all`     |Compiles all bootloader and kernel targets |
|`make efi`     |Compiles UEFI x86_64 disk image            |
|`make efi-aa64`|Compiles UEFI AArch64 (ARM64) disk image   |
|`make bios-32` |Compiles 32-bit Legacy BIOS Version        |
|`make bios-64` |Compiles 64-bit Legacy BIOS Version        |
|`make arm64`   |Compiles Bare-Metal ARM64 disk image       |
|`make riscv64` |Compiles Bare-Metal RISC-V 64 disk image   |
|`make clean`   |Removes the build directory                |

**Run Commands** *(Requires QEMU)*
|       Command     |           Description             |
|-------------------|-----------------------------------|
|`make run-efi`     |Runs the UEFI x86_64 Version       |
|`make run-efi-aa64`|Runs the UEFI AArch64 Version      |
|`make run-bios-32` |Runs the 32-bit Legacy BIOS Version|
|`make run-bios-64` |Runs the 64-bit Legacy BIOS Version|
|`make run-arm64`   |Runs the Bare-Metal ARM64 Version  |
|`make run-riscv64` |Runs the Bare-Metal RISC-V Version |

**Debug Commands** *(Requires QEMU)*
|       Command         |           Description                 |
|-----------------------|---------------------------------------|
|`make debug-efi`       |Debug the UEFI x86_64 Version          |
|`make debug-efi-aa64`  |Debug the UEFI AArch64 Version         |
|`make debug-bios-32`   |Debug the 32-bit Legacy BIOS Version   |
|`make debug-bios-64`   |Debug the 64-bit Legacy BIOS Version   |
|`make debug-arm64`     |Debug the Bare-Metal ARM64 Version     |
|`make debug-riscv64`   |Debug the Bare-Metal RISC-V Version    |

These will halt reboot/shutdown sequences and output a detailed CPU interrupt log into the `debug/` directory.

## License

This project is open-source and free to use for educational purposes. It is distributed under the **GPLv3 License**. 

You are highly encouraged to learn from this code, modify it, and share it. If you use this material in a public repository, book, tutorial, or any distributed project, **attribution is required**. Please include a link back to this original repository to help others find the source and learn.