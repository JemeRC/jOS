#ifndef STORAGE_MODEL_H
#define STORAGE_MODEL_H

// A synchronous controller for exercising the production split ring on the host.
// All transfers go through descriptor addresses, never through block callbacks.
#include <drivers/virtio/blk.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifndef MODEL_SECTORS
#define MODEL_SECTORS 4096
#endif

typedef struct {
    UINT32 regs[128], features, negotiated[2];
    UINT16 consumed;
    UINT32 reads, writes, flushes, fail_write;
    int legacy, fail, hang, short_reply, wrong_head, no_version;
    UINT64 phys;
    UINT8* dma;
    UINT8 image[MODEL_SECTORS * 512];
} StorageModel;

static void load_model(StorageModel* m, const char* path) {
    memset(m, 0, sizeof(*m));
    m->features = 1U << 9;
    m->regs[VR_MAX/4] = 128;
    m->regs[VR_CAPACITY/4] = MODEL_SECTORS;
    FILE* f = fopen(path, "rb");
    assert(f && fread(m->image, 1, sizeof(m->image), f) == sizeof(m->image));
    assert(fgetc(f) == EOF);
    fclose(f);
}

static UINT32 model_get(void* ctx, UINT32 reg) {
    StorageModel* m = ctx;
    if (reg == VR_FEATURE)
        return m->regs[VR_FEATURE_SEL/4] ? (UINT32)!m->no_version : m->features;
    return m->regs[reg/4];
}

static UINT64 model_addr(StorageModel* m, UINT32 reg) {
    return m->regs[reg/4] | ((UINT64)m->regs[reg/4 + 1] << 32);
}

static void model_notify(StorageModel* m) {
    assert(m->regs[VR_STATUS/4] == (m->legacy ? 7U : 15U));
    assert(m->regs[VR_SIZE/4] == 8);
    if (m->legacy) {
        assert(m->regs[VR_PAGE_SIZE/4] == 4096 && m->regs[VR_ALIGN/4] == 4096);
        assert(((UINT64)m->regs[VR_PFN/4]<<12) == m->phys);
    } else {
        assert(m->negotiated[1] == 1 && m->regs[VR_READY/4]);
        assert(model_addr(m, VR_DESC) == m->phys);
        assert(model_addr(m, VR_AVAIL) == m->phys+128);
        assert(model_addr(m, VR_USED) == m->phys+4096);
    }
    if (m->hang) return;
    UINT16* avail = (UINT16*)(m->dma+128);
    UINT16* used = (UINT16*)(m->dma+4096);
    UINT32 slot = m->consumed % 8;
    assert(avail[0] == 1 && avail[1] == (UINT16)(m->consumed + 1));
    assert(avail[2+slot] == 0);
    VirtDesc* desc = (VirtDesc*)m->dma;
    assert(desc[0].length == 16 && desc[0].flags == 1 && desc[0].addr == m->phys+8192);
    UINT32 type;
    UINT64 lba;
    memcpy(&type, m->dma+8192, 4);
    memcpy(&lba, m->dma+8200, 8);
    assert(lba < MODEL_SECTORS);
    assert(desc[0].next == (type == 4 ? 2 : 1));
    assert(desc[2].flags == 2 && desc[2].length == 1 && desc[2].addr == m->phys+8720);
    if (type != 4) {
        assert(desc[1].length == 512 && desc[1].addr == m->phys+8208);
        assert(desc[1].flags == (type ? 1 : 3) && desc[1].next == 2);
    }
    UINT8* data = m->dma + 8208;
    int failed = m->fail || (type == 1 && m->fail_write == m->writes+1);
    if (!failed) {
        if (type == 0) { memcpy(data, m->image + lba*512, 512); m->reads++; }
        else if (type == 1) {
            assert(!(m->features & 32));
            memcpy(m->image + lba*512, data, 512);
            m->writes++;
        } else { assert(type == 4); m->flushes++; }
    }
    m->dma[8720] = failed ? 1 : 0;
    UINT32 reply[] = { m->wrong_head ? 7U : 0U, type || m->short_reply ? 1U : 513U };
    memcpy(m->dma+4100+8*slot, reply, 8);
    used[1] = ++m->consumed;
    m->regs[VR_IRQ/4] = 1;
}

static void model_put(void* ctx, UINT32 reg, UINT32 value) {
    StorageModel* m = ctx;
    if (reg == VR_DRIVER) m->negotiated[m->regs[VR_DRIVER_SEL/4]] = value;
    if (reg == VR_ACK) m->regs[VR_IRQ/4] &= ~value;
    m->regs[reg/4] = value;
    if (reg == VR_NOTIFY) model_notify(m);
}

#endif
