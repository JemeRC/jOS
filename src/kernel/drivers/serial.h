// File: ./src/kernel/drivers/serial.h
// ==============================================================================
// jOS Early Serial Debug Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the minimal polling UART interface used to mirror boot
//              logs and panic screens to the host terminal (e.g. QEMU stdio)
//              even when the graphical framebuffer is unavailable or broken.
// ==============================================================================

#ifndef SERIAL_H
#define SERIAL_H

#include <bootinfo.h>


// ==============================================================================
// 0. PUBLIC SERIAL INTERFACE
// ==============================================================================
// Callers never deal with x86 I/O ports or ARM64/RISC-V MMIO addresses directly.
// The implementation selects the right hardware backend at compile time.

// Initializes the platform UART controller. hhdm_offset is used by MMIO-based
// backends (AArch64 PL011 and RISC-V NS16550A) and ignored on x86_64 Port I/O.
void serial_init(UINT64 hhdm_offset);

// Sends a single character over the serial line, expanding '\n' into "\r\n"
// so host terminal emulators return cleanly to column 0 on each new line.
void serial_putc(char c);

// Sends a null-terminated C string character by character over the serial line.
void serial_puts(const char* str);

#endif