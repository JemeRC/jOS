// Common boot path. Keep required initialization and mapping guards in all builds.
#include <arch/capabilities.h>
#include <arch/cpu.h>
#include <arch/irq.h>
#include <arch/time.h>
#include <bootinfo.h>
#include <drivers/core/device.h>
#include <drivers/input.h>
#include <exec/exec.h>
#include <fs/system.h>
#include <fs/vfs.h>
#include <lib/console.h>
#include <lib/klog.h>
#include <lib/panic.h>
#include <mm/kheap.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <sched/task.h>
#include <shell/jShell.h>
#include <syscall/syscall.h>
#if JOS_DEBUG
#include <debug/boot_tests.h>
#endif

#define JOS_VERSION "Alpha VI.3.3 preview"

#define BANNER_HI "\033[1;30m"
#define BANNER_LO "\033[1;37m"
#define BANNER_TX "\033[1;36m"
#define BANNER_DM "\033[90m"
#define RESET     "\033[0m"

static void print_boot_banner(void) {
    console_puts(
        "\n"
        BANNER_HI "      ▀ " BANNER_LO "▄▀▀▀▄ ▄▀▀▀▀     " BANNER_TX "jOS\n" RESET
        BANNER_HI "      █ " BANNER_LO "█   █  ▀▀▀▄     " BANNER_LO JOS_VERSION "\n" RESET
        BANNER_HI "   ▀▄▄▀ " BANNER_LO "▀▄▄▄▀ ▄▄▄▄▀     " BANNER_DM "arch: "
    );
    console_puts(ARCH_NAME);
    console_puts(RESET "\n\n");
}

extern char _text_start[], _rodata_start[];
static BootInfo g_boot_info;

static void run_init(void) {
    int pid, status;
    int rc = exec_spawn_init(&pid);
    if (rc != EXEC_OK) {
        klog_error("boot", "Cannot start /sbin/init (%s)", exec_strerror(rc));
        return;
    }
    if (!task_join_code(pid,&status)) PANIC("Cannot wait for init");
    klog_info("boot", "init exited (status %d)",status);
}

static void kernel_main(void* arg) {
    BootInfo* bi = arg;
    // 1. Verify the bootloader identity map is gone (NULL unmapped), the stack
    //    guard page remains unmapped, and active kernel regions are mapped.
    if (vmm_virt_to_phys(0ULL) != 0ULL) {
        PANIC("VMM test failed: address 0x0 is still mapped!");
    }
    if (vmm_virt_to_phys(VMM_KSTACK_GUARD) != 0ULL) {
        PANIC("VMM test failed: kernel stack guard page is mapped!");
    }
    if (vmm_virt_to_phys((UINT64)(unsigned long)_rodata_start) == 0ULL) {
        PANIC("VMM test failed: .rodata is not mapped!");
    }
    if (vmm_virt_to_phys(vmm_get_kernel_stack_top() - PAGE_SIZE) == 0ULL) {
        PANIC("VMM test failed: kernel stack top page is not mapped!");
    }

    // 2. Verify higher-half .text translates back to the bootloader-reported
    //    physical load address (guaranteed because .text.prologue sits first).
    UINT64 text_phys = vmm_virt_to_phys((UINT64)(unsigned long)_text_start);
    if (text_phys != bi->KernelPhysicalBase) {
        PANIC("VMM test failed: .text phys mismatch (0x%016llx != 0x%016llx)",
              (unsigned long long)text_phys,
              (unsigned long long)bi->KernelPhysicalBase);
    }

    irq_init();
#if JOS_DEBUG
    vmm_dump_info();
    vmm_smoke_test();
    string_smoke_test();
    irq_smoke_test();
#endif

    kheap_init();
#if JOS_DEBUG
    kheap_smoke_test();
#endif
    if (!time_init(bi->HhdmOffset,100U)) PANIC("Timer initialization failed");
    arch_enable_interrupts();
#if JOS_DEBUG
    time_smoke_test();
#endif
    drivers_init(bi);
    sched_init();
#if JOS_DEBUG
    sched_smoke_test();
#endif
    sched_set_quantum(SCHED_DEFAULT_QUANTUM);
    sched_set_preempt(1);
#if JOS_DEBUG
    sync_smoke_test(bi->HhdmOffset);
#endif

    int ready = system_mount();
    syscall_init(bi->HhdmOffset);
#if JOS_DEBUG
    if (!ready) PANIC("Debug filesystem setup failed");
    vfs_smoke_test();
    syscall_smoke_test();
    user_mode_smoke_test(bi->HhdmOffset);
#endif
    exec_init(bi->HhdmOffset);
#if JOS_DEBUG
    ready = elf64_smoke_test();
#endif
    input_init();
    if (!arch_input_init(bi->HhdmOffset))
        klog_warn("boot", "Hardware input unavailable on %s", ARCH_NAME);
    if (ready) run_init();
    if (vfs_sync()) klog_error("vfs","sync failed at session end");
    klog_info("shell", "Switching to kernel recovery shell");
    jShell_run();
    arch_halt_forever();
}

__attribute__((section(".text.prologue")))
#if defined(__riscv)
void _start(BootInfo* boot_info, UINT64 misa) {
    cpu_caps = cpu_riscv64(misa);
#else
void _start(BootInfo* boot_info) {
#endif
    // Reject mismatched or missing handoff structs before touching any hardware.
    if (!boot_info || boot_info->Magic != JOS_BOOT_MAGIC || boot_info->Version != JOS_BOOT_VERSION) {
        arch_halt_forever();
    }

    // Initialization order matters: console first so faults can print, then CPU
    // exception tables (GDT/IDT, VBAR_EL1, or stvec), then physical allocator.
    console_init(boot_info);
    arch_cpu_init();
    pmm_init(boot_info);
    print_boot_banner();
    klog_info("boot", "jOS %s (%s)", JOS_VERSION, ARCH_NAME);

    klog_info("boot", "jOS Alpha VI.3.3 preview (%s)",ARCH_NAME);
#if JOS_DEBUG
    pmm_smoke_test(boot_info);
#endif
    // Copy BootInfo into permanent kernel .bss, build and activate strict page
    // tables, then pivot onto the guarded kernel stack and never return here.
    g_boot_info = *boot_info;
    vmm_init(&g_boot_info);
    arch_switch_stack_and_call(vmm_get_kernel_stack_top(), kernel_main, &g_boot_info);
}
