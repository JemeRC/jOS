#ifndef JOS_BOOT_TESTS_H
#define JOS_BOOT_TESTS_H
#include <bootinfo.h>

void pmm_smoke_test(BootInfo* boot_info);
void vmm_smoke_test(void);
void string_smoke_test(void);
void irq_smoke_test(void);
void kheap_smoke_test(void);
void time_smoke_test(void);
void sched_smoke_test(void);
void sync_smoke_test(UINT64 hhdm_offset);
void vfs_smoke_test(void);
void syscall_smoke_test(void);
void user_mode_smoke_test(UINT64 hhdm_offset);
int elf64_smoke_test(void);

#endif
