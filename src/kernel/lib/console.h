// File: ./src/kernel/lib/console.h
// ==============================================================================
// jOS Kernel Text Console Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the unified text output interface layered above the
//              framebuffer, serial UART, and legacy x86_64 VGA text buffer so
//              kernel subsystems can print logs without knowing which display
//              backend is active.
// ==============================================================================

#ifndef CONSOLE_H
#define CONSOLE_H

#include <bootinfo.h>


// ==============================================================================
// 0. PUBLIC CONSOLE INTERFACE
// ==============================================================================
// All output routines mirror text to the serial port for reliable debugging
// and simultaneously draw to the screen whenever a video backend is available.

// Initializes serial logging first, then brings up either the graphical
// framebuffer console or (on x86_64 BIOS without VBE) legacy VGA text mode.
void console_init(const BootInfo* boot_info);

// Clears the visible screen backend and resets the cursor back to column 0, row 0.
void console_clear(void);

// Sets the active foreground and background colors using canonical 0x00RRGGBB
// values (see FB_COLOR_* constants in drivers/fb.h).
void console_set_color(UINT32 fg, UINT32 bg);

// Writes a single character, interpreting control codes ('\r', '\n', '\b', '\t')
// and scrolling the screen automatically when reaching the bottom row.
void console_putc(char c);

// Writes a null-terminated C string sequentially through console_putc().
void console_puts(const char* str);

#endif