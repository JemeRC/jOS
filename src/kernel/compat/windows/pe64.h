#ifndef JOS_PE64_H
#define JOS_PE64_H

#include <exec/exec.h>

#define PE_MAX_SECTIONS 32U
#define PE_MAX_IMPORTS 128U
#define PE_EXEC  0x20000000U
#define PE_WRITE 0x80000000U

typedef struct {
    UINT32 rva, size, offset, raw_size, flags;
} PeSection;

typedef struct {
    UINT64 base;
    UINT32 size, entry, headers, count;
    PeSection sections[PE_MAX_SECTIONS];
    UINT32 bindings;
    struct { UINT32 rva, slot; } imports[PE_MAX_IMPORTS];
} PePlan;

// Planning does not allocate frames, patch the file or execute guest code.
int pe64_plan(const UINT8* data, UINT64 size, ImageCPU target, PePlan* plan);
int pe64_load_memory(const UINT8* data, UINT64 size, ExecImage* out);

#endif
