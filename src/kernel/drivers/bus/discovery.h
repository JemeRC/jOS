#ifndef JOS_DISCOVERY_H
#define JOS_DISCOVERY_H

#include <bootinfo.h>
#include <stddef.h>

typedef UINT32 (*PciRead)(UINT16 bdf, UINT8 offset);
UINT32 pci_config_read(UINT16 bdf, UINT8 offset);
void pci_command_write(UINT16 bdf, UINT16 command);
int pci_enumerate(PciRead read_config);
UINT32 virtio_pci_type(UINT32 vendor, UINT32 id);
int virtio_mmio_register(UINT64 addr, UINT64 length, UINT32 magic, UINT32 version,
                         UINT32 type, UINT32 vendor);

#define MAX_TRANSPORTS 32U
typedef struct { UINT64 addr, length; } MmioRange;
typedef struct {
    UINT32 count;
    MmioRange ranges[MAX_TRANSPORTS];
} TransportList;

// Parse firmware data into values only. Perform no device I/O here.
int fdt_virtio(const UINT8* blob, size_t available, TransportList* list);
int acpi_root(const UINT8* rsdp, size_t available, UINT64* root, UINT32* width);
int acpi_table(const UINT8* data, size_t available, const char* signature);
typedef struct { UINT64 base, stride; UINT32 count; } VirtLayout;
extern const VirtLayout virt_arm64, virt_rv64;
void virt_discover(const BootInfo* boot, const VirtLayout* board);
const UINT8* firmware_bytes(const BootInfo* boot, UINT64 phys, UINT32 len);
void platform_discover(const BootInfo* boot);
#endif
