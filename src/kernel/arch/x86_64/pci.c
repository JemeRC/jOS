#include <arch/cpu.h>
#include <drivers/bus/discovery.h>
#include <lib/klog.h>

// PCI configuration mechanism 1, segment 0. Only the address selector is
// written. Preserve it across the transaction and never write configuration data.
static UINT32 config_read(UINT16 bdf, UINT8 offset) {
    UINT32 saved, value;
    UINT32 address = 0x80000000U | ((UINT32)bdf << 8) | (offset & 0xfcU);
    UINT64 flags = arch_irq_save();
    __asm__ volatile("inl %w1, %0" : "=a"(saved) : "d"(0xcf8));
    __asm__ volatile("outl %0, %w1" : : "a"(address), "d"(0xcf8));
    __asm__ volatile("inl %w1, %0" : "=a"(value) : "d"(0xcfc));
    __asm__ volatile("outl %0, %w1" : : "a"(saved), "d"(0xcf8));
    arch_irq_restore(flags);
    return value;
}

void platform_discover(const BootInfo* boot) {
    (void)boot;
    int rc = pci_enumerate(config_read);
    if (rc) klog_warn("pci", "Partial enumeration (%d)", rc);
    else klog_info("pci", "Segment 0 scan complete");
}
