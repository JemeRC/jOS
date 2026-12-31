#ifndef JOS_COMPAT_REGISTRY_H
#define JOS_COMPAT_REGISTRY_H

#include <exec/exec.h>

typedef enum { LOAD_NONE, LOAD_ELF64, LOAD_PE64 } CompatLoader;
typedef struct {
    ProcessABI abi;
    const char* name;
    const char* formats;
    CompatLoader loader;
    UINT32 cpu_mask;
    const char* scope;
} CompatProfile;

const CompatProfile* compat_profile(ProcessABI abi);
int compat_available(const CompatProfile* profile, ImageCPU host);
int compat_select(ImageInfo info, ImageCPU host, UINT32 flags, const CompatProfile** out);
ImageInfo compat_identify(const UINT8* data, UINT64 size);

#endif
