# jOS — Just an Operating System

## About

jOS is an Open-Source, Bare-Metal Operating System built for educating interested people in building their own Operating System "from scratch". The main purpose of this project is to demystify what is happening at the lowest level of programmable software and how it builds up to a usable interface for the average consumer.

The "j" in jOS stands for "just", meaning both "only an Operating System" (doing only what it is supposed to do) and "fair" (an open, accessible project where everyone has the right to learn and contribute).

The future vision of this project is to create a fully operational system that features:
*   **Custom Bootloaders** for each architecture available
*   **Hybrid Kernel** that can manage memory and processes
*   **Hardware Drivers** specific to each architecture, alongside general drivers (USB, Network, Storage, GPU)
*   **Init System** for managing user-space services
*   **Login Manager & Security Ring** for authentication and isolating users
*   **Desktop Environment (DE)** providing a complete graphical user interface 
*   **Native General Purpose Applications** (File Manager, Terminal, Text Editor, Browser)

## Current Stage

Currently, the project features a unified build system and successfully boots on the following x86 architectures:
*   **BIOS Legacy - i386 (32-bit)** 
*   **BIOS Legacy - x86_64 / AMD64 (64-bit)**
*   **UEFI (64-bit)**

In the future, the project aims to expand to these architectures:
*   **ARM (AArch64)**
*   **RISC-V**

## Project Structure

A brief overview of the project's architecture to help you navigate the codebase:

```text
jOS/
├── build/               # Compiled binaries, object files, and disk images (.img, .iso)
├── src/
│   ├── boot/            # Architecture-specific bootloaders
│   │   ├── bios/        # Legacy BIOS bootloaders
│   │   └── efi/         # 64-bit UEFI bootloader
│   ├── include/         # Core header files (e.g., bootinfo.h, elf.h)
│   └── kernel/          # The core operating system logic (C/C++ & Assembly)
│       └── legacy/      # Legacy kernel files specifically for BIOS
├── compile_flags.txt    # Compiler flags for language servers/IntelliSense
├── LICENCE              # The project's GPLv3 license
├── Makefile             # Unified build system commands
└── README.md            # You are here!
```
*(Note: This structure will evolve as more features and architectures are added.)*

## Prerequisites

To compile and run this operating system locally, you will need a Linux environment (or WSL on Windows) with the following tools installed:

**1. Build Tools & Emulation:**
*   `make` (Build automation)
*   `qemu-system-x86` (Virtual machine for testing)
*   `ovmf` (UEFI firmware for QEMU)

**2. Image Creation & File System Tools:**
*   `mtools` (Provides `mcopy`, `mmd` for FAT manipulation)
*   `dosfstools` (Provides `mkfs.fat` for disk formatting)

**3. Compilers & Assemblers:**
*   `nasm` (Netwide Assembler for BIOS bootloaders)
*   `x86_64-w64-mingw32-gcc` (MinGW compiler for UEFI bootloader)
*   `i686-elf-gcc` and `x86_64-elf-gcc` (GCC Cross-Compilers to compile the bare-metal kernel without host OS standard libraries)

## Compiling and Running
A unified ```Makefile``` is provided to easily build and test the OS in QEMU.

**To Build:**
```bash
make bios-32    # Compiles 32-bit Legacy BIOS Version 
make bios-64    # Compiles 64-bit Legacy BIOS Version
make efi        # Compiles UEFI Version
make            # Compiles All Versions
```
**To Run:** (Requires QEMU)
```bash
make run-bios-32    # Runs the 32-bit Legacy BIOS Version
make run-bios-64    # Runs the 64-bit Legacy BIOS Version
make run-efi        # Runs the UEFI Version
```

## License

This project is open-source and free to use for educational purposes. It is distributed under the **GPLv3 License**. 

You are highly encouraged to learn from this code, modify it, and share it. If you use this material in a public repository, book, tutorial, or any distributed project, **attribution is required**. Please include a link back to this original repository to help others find the source and learn.