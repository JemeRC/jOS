// File: ./src/kernel/drivers/serial.c
// ==============================================================================
// jOS Early Serial Driver Implementation
// Target:      x86_64 (COM1), AArch64 (PL011), RISC-V 64 (NS16550A)
// Description: Provides simple, interrupt-free polling output over each target's
//              primary UART so kernel diagnostics remain reliable during early
//              boot and inside fatal exception/panic handlers.
// ==============================================================================

#include <drivers/serial.h>


// ==============================================================================
// 0. SHARED DRIVER STATE
// ==============================================================================

// Guards against writing to UART hardware before serial_init() succeeds.
static int g_serial_ready = 0;


// ==============================================================================
// 1. ARCHITECTURE-SPECIFIC UART BACKENDS
// ==============================================================================
// Each platform talks to its serial controller differently: legacy PCs expose
// COM1 in a separate I/O port space, while ARM64 and RISC-V map UART registers
// directly into physical memory (accessed by the kernel through HHDM).

#if defined(__x86_64__)
    // Legacy PC I/O port base address for COM1 (spans 0x3F8..0x3FF).
    #define COM1_PORT 0x3F8U

    // Writes one byte to an x86 I/O port. 'volatile' prevents the compiler from
    // removing hardware writes that have no visible effect on normal RAM.
    static inline void outb(UINT16 port, UINT8 val) {
        __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port));
    }

    // Reads one byte from an x86 I/O port and returns it to the caller.
    static inline UINT8 inb(UINT16 port) {
        UINT8 val;
        __asm__ __volatile__("inb %1, %0" : "=a"(val) : "Nd"(port));
        return val;
    }

    // Probes and configures the 16550-compatible COM1 UART at 38400 baud, 8N1.
    void serial_init(UINT64 hhdm_offset) {
        // Port I/O bypasses paging completely, so HHDM is not needed on x86_64.
        (void)hhdm_offset;

        // Line Status Register (+5) reading 0xFF indicates a floating bus (no UART).
        if (inb(COM1_PORT + 5) == 0xFF) {
            g_serial_ready = 0;
            return;
        }

        // Disable UART interrupts (polling mode only).
        outb(COM1_PORT + 1, 0x00);

        // Enable DLAB (bit 7 of LCR) to expose the baud-rate divisor registers.
        outb(COM1_PORT + 3, 0x80);

        // Set divisor = 3 (115200 Hz base clock / 3 = 38400 baud), low byte then high.
        outb(COM1_PORT + 0, 0x03);
        outb(COM1_PORT + 1, 0x00);

        // Clear DLAB and configure 8 data bits, no parity, 1 stop bit (8N1).
        outb(COM1_PORT + 3, 0x03);

        // Enable and flush both RX/TX FIFOs with a 14-byte interrupt threshold.
        outb(COM1_PORT + 2, 0xC7);

        // Assert DTR, RTS, and OUT2 to mark the serial link ready.
        outb(COM1_PORT + 4, 0x0B);
        g_serial_ready = 1;
    }

    // Sends one raw byte out of COM1 after waiting for the transmitter buffer.
    static void serial_raw_putc(char c) {
        if (!g_serial_ready) return;

        // Bounded poll on LSR bit 5 (THRE = Transmit Holding Register Empty) so
        // missing or stalled hardware cannot hang the kernel indefinitely.
        for (UINT32 tries = 0; tries < 100000U; tries++) {
            if (inb(COM1_PORT + 5) & 0x20) break;
        }
        outb(COM1_PORT, (UINT8)c);
    }

#elif defined(__aarch64__)
    // Fixed physical MMIO registers for QEMU 'virt' PrimeCell PL011 UART0.
    #define PL011_PHYS_BASE 0x09000000ULL
    #define PL011_DR_OFF    0x00U       // Data Register (write to transmit byte)
    #define PL011_FR_OFF    0x18U       // Flag Register (FIFO status flags)
    #define PL011_FR_TXFF   (1U << 5)   // 1 when the Transmit FIFO is full

    // Virtual MMIO base pointer (32-bit registers accessed via 'volatile').
    static volatile UINT32* g_uart_base = 0;

    // Maps PL011 UART0 into virtual memory via HHDM. Firmware/QEMU already
    // configures the baud rate and framing on the 'virt' machine.
    void serial_init(UINT64 hhdm_offset) {
        g_uart_base = (volatile UINT32*)(hhdm_offset + PL011_PHYS_BASE);
        g_serial_ready = 1;
    }

    // Sends one raw byte through the PL011 data register.
    static void serial_raw_putc(char c) {
        if (!g_serial_ready || !g_uart_base) return;

        // Divide byte offsets by 4 because g_uart_base is a UINT32 pointer.
        // Wait until TXFF clears so the outgoing FIFO does not drop bytes.
        for (UINT32 tries = 0; tries < 100000U; tries++) {
            if ((g_uart_base[PL011_FR_OFF / 4] & PL011_FR_TXFF) == 0) break;
        }
        g_uart_base[PL011_DR_OFF / 4] = (UINT32)(UINT8)c;
    }

#elif defined(__riscv) || defined(__riscv__)
    // Fixed physical MMIO registers for QEMU 'virt' NS16550A UART0 (8-bit wide).
    #define NS16550_PHYS_BASE 0x10000000ULL
    #define NS16550_THR_OFF   0U        // Transmit Holding Register
    #define NS16550_IER_OFF   1U        // Interrupt Enable Register
    #define NS16550_FCR_OFF   2U        // FIFO Control Register
    #define NS16550_LCR_OFF   3U        // Line Control Register
    #define NS16550_LSR_OFF   5U        // Line Status Register
    #define NS16550_LSR_THRE  0x20U     // 1 when THR is empty and ready for data

    // Virtual MMIO base pointer (byte-addressed registers marked 'volatile').
    static volatile UINT8* g_uart_base = 0;

    // Maps NS16550A UART0 through HHDM and configures polling mode with 8N1.
    void serial_init(UINT64 hhdm_offset) {
        g_uart_base = (volatile UINT8*)(hhdm_offset + NS16550_PHYS_BASE);
        g_uart_base[NS16550_IER_OFF] = 0x00;  // Disable interrupts
        g_uart_base[NS16550_LCR_OFF] = 0x03;  // 8 data bits, no parity, 1 stop bit
        g_uart_base[NS16550_FCR_OFF] = 0x07;  // Enable and clear RX/TX FIFOs
        g_serial_ready = 1;
    }

    // Sends one raw byte once the transmitter holding register reports empty.
    static void serial_raw_putc(char c) {
        if (!g_serial_ready || !g_uart_base) return;

        // Bounded poll on THRE prevents freezing if the UART stops responding.
        for (UINT32 tries = 0; tries < 100000U; tries++) {
            if (g_uart_base[NS16550_LSR_OFF] & NS16550_LSR_THRE) break;
        }
        g_uart_base[NS16550_THR_OFF] = (UINT8)c;
    }

#else
    // No-op stubs for unsupported targets so the kernel still links cleanly.
    void serial_init(UINT64 hhdm_offset) { (void)hhdm_offset; }
    static void serial_raw_putc(char c)  { (void)c; }
#endif


// ==============================================================================
// 2. COMMON OUTPUT WRAPPERS
// ==============================================================================

// Transmits one character, prepending '\r' before '\n' because serial terminals
// treat LF as "move down" only and require CR to jump back to the left margin.
void serial_putc(char c) {
    if (c == '\n') {
        serial_raw_putc('\r');
    }
    serial_raw_putc(c);
}

// Transmits a null-terminated C string over serial, ignoring NULL pointers.
void serial_puts(const char* str) {
    if (!str) return;
    while (*str) {
        serial_putc(*str++);
    }
}