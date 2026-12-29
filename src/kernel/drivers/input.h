// File: ./src/kernel/drivers/input.h
// ==============================================================================
// jOS Portable Character Input Buffer Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares an IRQ-safe circular byte buffer backed by a WaitQueue.
//              Hardware RX handlers (serial UART / PS/2 keyboard) push bytes
//              via input_push_char(), while consumer tasks block cleanly in
//              TASK_BLOCKED via input_getc() with zero busy-waiting.
// ==============================================================================

#ifndef DRIVERS_INPUT_H
#define DRIVERS_INPUT_H

#include <bootinfo.h>

#define INPUT_BUF_SIZE 256U

// Initializes the circular buffer and WaitQueue (call after sched_init() or early).
void   input_init(void);

// IRQ-safe producer: pushes one received byte and wakes one blocked reader.
// Returns 1 on success, 0 if the buffer is full (byte dropped) or uninitialized.
int    input_push_char(char c);

// Blocking consumer (task context only): sleeps in TASK_BLOCKED until a byte arrives.
char   input_getc(void);
void   input_wake_readers(void);

// Non-blocking consumer: writes the next byte to *out and returns 1, or 0 if empty.
int    input_try_getc(char* out);

// Diagnostic count of bytes dropped because the ring buffer was full.
UINT64 input_get_dropped(void);

// Optional per-arch RX IRQ registration hook (weak default returns 0).
int    arch_input_init(UINT64 hhdm_offset);

#endif
