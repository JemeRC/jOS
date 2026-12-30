// File: ./src/kernel/arch/x86_64/timer_x86_64.c
// ==============================================================================
// jOS x86_64 Timer Backend (Remapped 8259 PIC + PIT Channel 0)
// Target:      x86_64 (BIOS & UEFI, Ring 0)
// Description: Remaps legacy 8259 PIC IRQs 0..15 to IDT vectors 32..47 (avoiding
//              collision with CPU exceptions 0..31), programs PIT channel 0 in
//              rate-generator mode (Mode 2) at tick_hz, and provides monotonic
//              time_arch_read_counter() ticks counted via IRQ0 (vector 32).
// ==============================================================================

#include <arch/time.h>
#include <arch/irq.h>
#include <lib/kprintf.h>
#include <lib/panic.h>

// IDT vector assigned to PIC IRQ0 (Timer).
#define X64_IRQ0_VECTOR    32U

// Legacy 8259 PIC I/O ports.
#define PIC1_CMD           0x20U
#define PIC1_DATA          0x21U
#define PIC2_CMD           0xA0U
#define PIC2_DATA          0xA1U
#define PIC_EOI            0x20U

// Intel 8253/8254 PIT I/O ports and base oscillator frequency (~1.193182 MHz).
#define PIT_CH0_DATA       0x40U
#define PIT_CMD            0x43U
#define PIT_BASE_HZ        1193182ULL

static volatile UINT64 g_pit_ticks = 0ULL;
static UINT32          g_tick_hz   = 0U;

static inline void outb(UINT16 port, UINT8 val) {
    __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port) : "memory");
}

static inline void io_wait(void) {
    outb(0x80U, 0U);
}

static void pic_remap(UINT8 offset1, UINT8 offset2) {
    // ICW1: start initialization sequence (cascade mode, ICW4 needed).
    outb(PIC1_CMD, 0x11U); io_wait();
    outb(PIC2_CMD, 0x11U); io_wait();

    // ICW2: vector offsets (master = 32, slave = 40).
    outb(PIC1_DATA, offset1); io_wait();
    outb(PIC2_DATA, offset2); io_wait();

    // ICW3: cascade wiring (slave on IRQ2).
    outb(PIC1_DATA, 0x04U); io_wait();
    outb(PIC2_DATA, 0x02U); io_wait();

    // ICW4: 8086/88 mode.
    outb(PIC1_DATA, 0x01U); io_wait();
    outb(PIC2_DATA, 0x01U); io_wait();

    // Mask all IRQ lines except IRQ0 (timer) on master PIC.
    outb(PIC1_DATA, 0xFEU); io_wait();
    outb(PIC2_DATA, 0xFFU); io_wait();
}

static void x64_timer_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    g_pit_ticks++;
    time_tick_increment();

    // Acknowledge IRQ0 on the master PIC before returning via iretq.
    outb(PIC1_CMD, PIC_EOI);
}

int time_arch_init(UINT64 hhdm_offset, UINT32 tick_hz) {
    (void)hhdm_offset;

    if (tick_hz == 0U || tick_hz > (UINT32)PIT_BASE_HZ) {
        PANIC("TIMER (x86_64): invalid tick_hz=%u", tick_hz);
    }

    UINT64 divisor = (PIT_BASE_HZ + tick_hz - 1ULL) / (UINT64)tick_hz;
    if (divisor == 0ULL) divisor = 1ULL;
    if (divisor > 65535ULL) divisor = 65535ULL;

    g_pit_ticks = 0ULL;
    g_tick_hz   = tick_hz;

    if (!irq_register(X64_IRQ0_VECTOR, x64_timer_irq_handler, 0)) {
        PANIC("TIMER (x86_64): failed to register IRQ vector %u", X64_IRQ0_VECTOR);
    }

    // Remap 8259 PIC to vectors 32..47 and unmask only IRQ0.
    pic_remap(32U, 40U);

    // Program PIT Channel 0: lobyte/hibyte, Mode 2 (rate generator), binary.
    outb(PIT_CMD, 0x34U);
    outb(PIT_CH0_DATA, (UINT8)(divisor & 0xFFU));
    outb(PIT_CH0_DATA, (UINT8)((divisor >> 8) & 0xFFU));

    boot_trace("[OK] x86_64 PIT+PIC timer armed (pit_base=%llu Hz, tick=%u Hz, vec=%u, div=%llu)\n",
            (unsigned long long)PIT_BASE_HZ,
            tick_hz,
            X64_IRQ0_VECTOR,
            (unsigned long long)divisor);
    return 1;
}

UINT64 time_arch_read_counter(void) {
    return g_pit_ticks;
}

UINT64 time_arch_get_freq_hz(void) {
    return (UINT64)g_tick_hz;
}

UINT32 time_arch_get_irq(void) {
    return X64_IRQ0_VECTOR;
}
