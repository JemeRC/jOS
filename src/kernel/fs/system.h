#ifndef JOS_SYSTEM_H
#define JOS_SYSTEM_H
#include <bootinfo.h>

typedef struct { const UINT8* start; const UINT8* end; } UserImage;

// Boot task only. A false result hands the console to jShell.
int system_mount(void);
#endif
