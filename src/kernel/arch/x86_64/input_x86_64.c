// File: ./src/kernel/arch/x86_64/input_x86_64.c
// ==============================================================================
// jOS x86_64 Input Driver (COM1 Serial IRQ4 + i8042 PS/2 Keyboard IRQ1)
// Target:      x86_64 (BIOS & UEFI, QEMU pc / i440FX)
// Description: Registers IRQ handlers for COM1 (vector 36) and the PS/2 keyboard
//              (vector 33), pushing decoded ASCII bytes into the WaitQueue-backed
//              ring buffer in drivers/input.c.
// ==============================================================================

#include <drivers/input.h>
#include <arch/cpu.h>
#include <arch/irq.h>
#include <lib/kprintf.h>

// Legacy 8259 PIC (remapped to vectors 32..47 by timer_x86_64.c).
#define PIC1_CMD          0x20U
#define PIC1_DATA         0x21U
#define PIC_EOI           0x20U

#define X64_IRQ1_LINE     1U
#define X64_IRQ4_LINE     4U
#define X64_IRQ1_VECTOR   33U   // PS/2 Keyboard
#define X64_IRQ4_VECTOR   36U   // COM1 Serial UART

// COM1 UART registers.
#define COM1_PORT         0x3F8U

// i8042 PS/2 controller ports.
#define PS2_DATA_PORT     0x60U
#define PS2_STATUS_PORT   0x64U
#define PS2_CMD_PORT      0x64U

static inline void outb(UINT16 port, UINT8 val) {
    __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port) : "memory");
}

static inline UINT8 inb(UINT16 port) {
    UINT8 val;
    __asm__ __volatile__("inb %1, %0" : "=a"(val) : "Nd"(port) : "memory");
    return val;
}

static inline void io_wait(void) {
    outb(0x80U, 0U);
}

static void pic_unmask_master_irq(UINT8 irq_line) {
    UINT8 mask = inb(PIC1_DATA);
    mask &= (UINT8)~(1U << irq_line);
    outb(PIC1_DATA, mask);
    io_wait();
}

// ==============================================================================
// 1. COM1 SERIAL RX (IRQ4 -> VECTOR 36)
// ==============================================================================

static void x64_com1_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    // Drain the full RX FIFO while LSR bit 0 (Data Ready) stays set so the
    // edge-triggered PIC line never stalls with unread bytes waiting.
    for (UINT32 i = 0U; i < 64U && (inb(COM1_PORT + 5U) & 0x01U); i++) {
        UINT8 ch = inb(COM1_PORT);
        input_push_char((char)ch);
    }

    outb(PIC1_CMD, PIC_EOI);
}

static int x64_com1_rx_init(void) {
    if (inb(COM1_PORT + 5U) == 0xFFU) {
        return 0;
    }

    if (!irq_register(X64_IRQ4_VECTOR, x64_com1_irq_handler, 0)) {
        return 0;
    }

    UINT64 flags = arch_irq_save();
    outb(COM1_PORT + 1U, 0x00U); // Mask UART interrupts while reconfiguring
    outb(COM1_PORT + 2U, 0x07U); // Enable + clear FIFOs, 1-byte RX trigger
    outb(COM1_PORT + 4U, 0x0BU); // DTR | RTS | OUT2 (required to gate IRQ4)

    // Flush any stale bytes received before interrupts were armed.
    for (UINT32 i = 0U; i < 64U && (inb(COM1_PORT + 5U) & 0x01U); i++) {
        (void)inb(COM1_PORT);
    }

    pic_unmask_master_irq(X64_IRQ4_LINE);
    outb(COM1_PORT + 1U, 0x01U); // ERBFI: enable Received Data Available IRQ
    arch_irq_restore(flags);

    boot_trace("[OK] x86_64 COM1 RX armed (irq=4, vec=%u)\n", X64_IRQ4_VECTOR);
    return 1;
}

// ==============================================================================
// 2. PS/2 KEYBOARD (IRQ1 -> VECTOR 33, SCANCODE SET 1, US QWERTY)
// ==============================================================================

static int g_ps2_ctrl    = 0;
static int g_ps2_e0      = 0;
static int g_ps2_shift_l = 0;
static int g_ps2_shift_r = 0;
static int g_ps2_caps    = 0;

static const char g_sc1_normal[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0',
    [0x0C] = '-', [0x0D] = '=', [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '[', [0x1B] = ']', [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = ';',
    [0x28] = '\'', [0x29] = '`', [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x37] = '*', [0x39] = ' '
};

static const char g_sc1_shift[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0A] = '(', [0x0B] = ')',
    [0x0C] = '_', [0x0D] = '+', [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R', [0x14] = 'T',
    [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I', [0x18] = 'O', [0x19] = 'P',
    [0x1A] = '{', [0x1B] = '}', [0x1C] = '\n',
    [0x1E] = 'A', [0x1F] = 'S', [0x20] = 'D', [0x21] = 'F', [0x22] = 'G',
    [0x23] = 'H', [0x24] = 'J', [0x25] = 'K', [0x26] = 'L', [0x27] = ':',
    [0x28] = '"', [0x29] = '~', [0x2B] = '|',
    [0x2C] = 'Z', [0x2D] = 'X', [0x2E] = 'C', [0x2F] = 'V', [0x30] = 'B',
    [0x31] = 'N', [0x32] = 'M', [0x33] = '<', [0x34] = '>', [0x35] = '?',
    [0x37] = '*', [0x39] = ' '
};

static int ps2_wait_write(void) {
    for (UINT32 i = 0U; i < 100000U; i++) {
        if ((inb(PS2_STATUS_PORT) & 0x02U) == 0U) return 1;
    }
    return 0;
}

static int ps2_wait_read(void) {
    for (UINT32 i = 0U; i < 100000U; i++) {
        if ((inb(PS2_STATUS_PORT) & 0x01U) != 0U) return 1;
    }
    return 0;
}

static void ps2_flush_output(void) {
    for (UINT32 i = 0U; i < 32U && (inb(PS2_STATUS_PORT) & 0x01U); i++) {
        (void)inb(PS2_DATA_PORT);
    }
}

static void ps2_handle_scancode(UINT8 sc) {
    if (sc == 0xE0U) {
        g_ps2_e0 = 1;
        return;
    }

    int is_e0    = g_ps2_e0;
    g_ps2_e0     = 0;
    int released = (sc & 0x80U) != 0U;
    UINT8 code   = sc & 0x7FU;

    if (code == 0x1DU) {
        int mask = is_e0 ? 2 : 1;
        if (released) g_ps2_ctrl &= ~mask;
        else g_ps2_ctrl |= mask;
        return;
    }
    if (is_e0) {
        if (!released) {
            // Match the escape sequences sent by a serial terminal.
            const char* seq = "";
            switch (code) {
                case 0x48: seq = "\033[A"; break;
                case 0x50: seq = "\033[B"; break;
                case 0x4D: seq = "\033[C"; break;
                case 0x4B: seq = "\033[D"; break;
                case 0x47: seq = "\033[H"; break;
                case 0x4F: seq = "\033[F"; break;
                case 0x53: seq = "\033[3~"; break;
            }
            while (*seq) input_push_char(*seq++);
            if (code == 0x1CU) input_push_char('\n'); // Keypad Enter
            if (code == 0x35U) input_push_char('/');  // Keypad Slash
        }
        return;
    }

    if (code == 0x2AU) { g_ps2_shift_l = !released; return; }
    if (code == 0x36U) { g_ps2_shift_r = !released; return; }
    if (code == 0x3AU) {
        if (!released) g_ps2_caps ^= 1;
        return;
    }

    if (released) return;

    char base  = g_sc1_normal[code];
    if (base == '\0') return;

    int shift  = g_ps2_shift_l || g_ps2_shift_r;
    int letter = (base >= 'a' && base <= 'z');
    if (g_ps2_ctrl && letter) {
        input_push_char((char)(base - 'a' + 1));
        return;
    }
    int upper  = letter ? (shift ^ g_ps2_caps) : shift;
    char out   = upper ? g_sc1_shift[code] : base;
    if (out != '\0') {
        input_push_char(out);
    }
}

static void x64_ps2_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    for (UINT32 i = 0U; i < 16U; i++) {
        UINT8 status = inb(PS2_STATUS_PORT);
        if ((status & 0x01U) == 0U) break;
        UINT8 sc = inb(PS2_DATA_PORT);
        // Bit 5 indicates AUX (mouse) data; only decode keyboard bytes.
        if ((status & 0x20U) == 0U) {
            ps2_handle_scancode(sc);
        }
    }

    outb(PIC1_CMD, PIC_EOI);
}

static int x64_ps2_init(void) {
    if (inb(PS2_STATUS_PORT) == 0xFFU) {
        return 0;
    }

    if (!irq_register(X64_IRQ1_VECTOR, x64_ps2_irq_handler, 0)) {
        return 0;
    }

    UINT64 flags = arch_irq_save();
    ps2_flush_output();

    if (!ps2_wait_write()) goto timeout;
    outb(PS2_CMD_PORT, 0x20U);
    if (!ps2_wait_read()) goto timeout;
    UINT8 cfg = inb(PS2_DATA_PORT);
    cfg |= 0x41U;          // Enable IRQ1 and Set 1 translation.
    cfg &= (UINT8)~0x10U;  // Enable port 1 clock.
    if (!ps2_wait_write()) goto timeout;
    outb(PS2_CMD_PORT, 0x60U);
    if (!ps2_wait_write()) goto timeout;
    outb(PS2_DATA_PORT, cfg);
    if (!ps2_wait_write()) goto timeout;

    ps2_flush_output();
    pic_unmask_master_irq(X64_IRQ1_LINE);
    arch_irq_restore(flags);

    boot_trace("[OK] x86_64 PS/2 keyboard armed (irq=1, vec=%u)\n", X64_IRQ1_VECTOR);
    return 1;

timeout:
    outb(PIC1_DATA, (UINT8)(inb(PIC1_DATA) | (1U << X64_IRQ1_LINE)));
    irq_unregister(X64_IRQ1_VECTOR);
    arch_irq_restore(flags);
    kprintf("[WARN] PS/2 initialization timed out, IRQ1 disabled\n");
    return 0;
}

int arch_input_init(UINT64 hhdm_offset) {
    (void)hhdm_offset;
    int com_ok = x64_com1_rx_init();
    int ps2_ok = x64_ps2_init();
    return (com_ok || ps2_ok) ? 1 : 0;
}
