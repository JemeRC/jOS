#ifndef JOS_DEVICE_H
#define JOS_DEVICE_H

#include <bootinfo.h>
#include <stddef.h>

#define DEVICE_MAX 96U
#define DRIVER_MAX 16U
#define DEVICE_LINE 160U
#define DEVICE_CAPACITY ((DEVICE_MAX + 1U) * DEVICE_LINE)

typedef enum { BUS_PLATFORM, BUS_PCI, BUS_VIRTIO_MMIO } DeviceBus;
typedef struct Device Device;
typedef struct Driver Driver;
typedef struct BlockDevice BlockDevice;

// The registry copies descriptors. Names, driver tables and attached
// objects must remain valid until removal. Mutation is boot-only, serialized.
// A driver returning a negative probe status must unwind its own resources.
struct Driver {
    const char* name;
    int (*match)(const Device*);
    int (*probe)(Device*);
    void (*remove)(Device*);
};

struct Device {
    DeviceBus bus;
    const char* name;
    UINT64 address;          // PCI bus:slot.function encoded as BDF, or MMIO PA
    UINT64 length;
    UINT32 vendor, id;
    UINT32 pci_class;        // 24-bit class/subclass/interface
    UINT32 bars[6];          // Raw BARs, never resized or enabled during discovery
    UINT32 irq;              // PCI interrupt line, 0xff if unknown
    UINT32 virtio_type;      // 0 for other devices
    const Driver* driver;
    int probe_error;
    const BlockDevice* block;
};

enum { DEV_OK, DEV_INVALID = -1, DEV_DUPLICATE = -2, DEV_FULL = -3, DEV_MISSING = -4 };

int device_register(const Device* description);
int driver_register(const Driver* driver);
int driver_unregister(const Driver* driver);
UINT32 device_count(void);
const Device* device_at(UINT32 index);
size_t devices_snapshot(char* dst, size_t capacity);
void devices_dump(void);
void drivers_init(const BootInfo* boot);

#endif
