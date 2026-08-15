// File: ./src/kernel/kernel.c
// ==============================================================================
// jOS Kernel Entry Point
// Target:  x86_64 Architecture
// Description: The main entry point for the kernel after the bootloader handoff.
// ==============================================================================

#include <bootinfo.h>


void put_pixel(Framebuffer* fb, UINT32 x, UINT32 y, UINT32 color) {
    if (x >= fb->Width || y >= fb->Height) {
        return;
    }

    UINT32* pixel_ptr = (UINT32*)fb->BaseAddress;
    pixel_ptr[y * fb->PixelsPerScanLine + x] = color;
}

void clear_screen(Framebuffer* fb, UINT32 color) {
    for (UINT32 y = 0; y < fb->Height; y++) {
        for (UINT32 x = 0; x < fb->Width; x++) {
            put_pixel(fb, x, y, color);
        }
    }
}

void _start(BootInfo* boot_info) {
    
    UINT32 COLOR_BACKGROUND = 0x00101010; 

    clear_screen(&(boot_info->Framebuffer), COLOR_BACKGROUND);

    while (1) {
        __asm__ __volatile__("hlt");
    }
}