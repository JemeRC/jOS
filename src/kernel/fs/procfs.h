#ifndef JOS_PROCFS_H
#define JOS_PROCFS_H

// Called once at boot, after installing the real or in-memory root.
int procfs_mount(void);

#endif
