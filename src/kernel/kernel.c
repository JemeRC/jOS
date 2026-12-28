// File: ./src/kernel/kernel.c
#include "bootinfo.h"

// ==============================================================================
// ARCHITECTURE-SPECIFIC MACROS
// ==============================================================================

#if defined(__aarch64__)
    #define CPU_HALT() __asm__ __volatile__("wfi")
#elif defined(__x86_64__)
    #define CPU_HALT() __asm__ __volatile__("hlt")
#elif defined(__riscv) || defined(__riscv__)
    #define CPU_HALT() __asm__ __volatile__("wfi")
#else
    #error "Unsupported architecture."
#endif


const UINT8 font[128][8] = {
    ['K'] = {0x42, 0x44, 0x48, 0x70, 0x48, 0x44, 0x42, 0x00},
    ['e'] = {0x00, 0x00, 0x3c, 0x52, 0x7e, 0x40, 0x3c, 0x00},
    ['r'] = {0x00, 0x00, 0x5c, 0x62, 0x40, 0x40, 0x40, 0x00},
    ['n'] = {0x00, 0x00, 0x5c, 0x62, 0x62, 0x62, 0x62, 0x00},
    ['l'] = {0x60, 0x20, 0x20, 0x20, 0x20, 0x20, 0x70, 0x00},
    [' '] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    ['L'] = {0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7e, 0x00},
    ['o'] = {0x00, 0x00, 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x00},
    ['a'] = {0x00, 0x00, 0x3c, 0x02, 0x3e, 0x42, 0x3e, 0x00},
    ['d'] = {0x02, 0x02, 0x3e, 0x42, 0x42, 0x42, 0x3e, 0x00},
    ['S'] = {0x3c, 0x42, 0x40, 0x3c, 0x02, 0x42, 0x3c, 0x00},
    ['u'] = {0x00, 0x00, 0x42, 0x42, 0x42, 0x42, 0x3e, 0x00},
    ['c'] = {0x00, 0x00, 0x3c, 0x40, 0x40, 0x40, 0x3c, 0x00},
    ['s'] = {0x00, 0x00, 0x3e, 0x40, 0x3c, 0x02, 0x3c, 0x00},
    ['f'] = {0x1c, 0x22, 0x20, 0x7c, 0x20, 0x20, 0x20, 0x00},
    ['y'] = {0x00, 0x00, 0x42, 0x42, 0x42, 0x3e, 0x02, 0x3c}
};

void put_pixel(const FrameBuffer* fb, UINT64 fb_base, UINT32 x, UINT32 y, UINT32 color) {
    if (x >= fb->Width || y >= fb->Height) return;

    UINT32 bytes_per_pixel = fb->Bpp / 8;
    if (bytes_per_pixel == 0) return;

    UINT64 byte_offset = ((UINT64)y * fb->Pitch) + ((UINT64)x * bytes_per_pixel);
    if (fb->BufferSize != 0 && (byte_offset + bytes_per_pixel) > fb->BufferSize) return;

    UINT8* pixel = (UINT8*)(fb_base + byte_offset);
    UINT8 red    = (color >> 16) & 0xFF;
    UINT8 green  = (color >> 8)  & 0xFF;
    UINT8 blue   = color & 0xFF;

    if (fb->Bpp == 32) {
        if (fb->Format == FB_FORMAT_RGBX32) {
            ((volatile UINT8*)pixel)[0] = red;
            ((volatile UINT8*)pixel)[1] = green;
            ((volatile UINT8*)pixel)[2] = blue;
            ((volatile UINT8*)pixel)[3] = 0;
        } else {
            *(volatile UINT32*)pixel = color;
        }
    } else if (fb->Bpp == 24) {
        if (fb->Format == FB_FORMAT_RGB24) {
            ((volatile UINT8*)pixel)[0] = red;
            ((volatile UINT8*)pixel)[1] = green;
            ((volatile UINT8*)pixel)[2] = blue;
        } else {
            ((volatile UINT8*)pixel)[0] = blue;
            ((volatile UINT8*)pixel)[1] = green;
            ((volatile UINT8*)pixel)[2] = red;
        }
    }
}

void draw_char(const FrameBuffer* fb, UINT64 fb_base, char c, UINT32 x, UINT32 y, UINT32 fg_color, UINT32 bg_color) {
    UINT8 index = (UINT8)c;
    if (index >= 128) return;

    const UINT8* glyph = font[index];

    for (int cy = 0; cy < 8; cy++) {
        for (int cx = 0; cx < 8; cx++) {
            if (glyph[cy] & (0x80 >> cx)) {
                put_pixel(fb, fb_base, x + cx, y + cy, fg_color);
            } else {
                put_pixel(fb, fb_base, x + cx, y + cy, bg_color);
            }
        }
    }
}

void draw_string(const FrameBuffer* fb, UINT64 fb_base, const char* str, UINT32 x, UINT32 y, UINT32 fg_color, UINT32 bg_color) {
    UINT32 current_x = x;
    while (*str) {
        draw_char(fb, fb_base, *str, current_x, y, fg_color, bg_color);
        current_x += 8;
        str++;
    }
}

// ------------------------------------------------------------------------------
// ENTRY POINT-UL KERNELULUI (_start)
// ------------------------------------------------------------------------------
__attribute__((section(".text.prologue")))
void _start(BootInfo* boot_info) {
    if (!boot_info || boot_info->Magic != JOS_BOOT_MAGIC || boot_info->Version != JOS_BOOT_VERSION) {
        while (1) {
            CPU_HALT();
        }
    }

    const char* text = "Kernel Loaded Succesfully";

    if (boot_info->Framebuffer.BaseAddress == 0 || boot_info->Framebuffer.Bpp == 0) {
        #if defined(__x86_64__)
            UINT8* vga = (UINT8*)(boot_info->HhdmOffset + 0xB8000ULL);
            for (int i = 0; i < 80 * 25 * 2; i += 2) {
                vga[i] = ' ';
                vga[i + 1] = 0x0F;
            }
            UINT32 offset = (12 * 80 + 27) * 2;
            while (*text) {
                vga[offset++] = *text++;
                vga[offset++] = 0x0F;
            }
            while (1) CPU_HALT();
        #else
            while (1) CPU_HALT();
        #endif
    }

    UINT64 fb_base = boot_info->HhdmOffset + boot_info->Framebuffer.BaseAddress;

    UINT32 white = 0x00FFFFFF;
    UINT32 black = 0x00000000;

    UINT32 text_width  = 25 * 8;
    UINT32 text_height = 8;

    UINT32 start_x = (boot_info->Framebuffer.Width > text_width)
                         ? (boot_info->Framebuffer.Width - text_width) / 2
                         : 0;
    UINT32 start_y = (boot_info->Framebuffer.Height > text_height)
                         ? (boot_info->Framebuffer.Height - text_height) / 2
                         : 0;

    for (UINT32 y = 0; y < boot_info->Framebuffer.Height; y++) {
        for (UINT32 x = 0; x < boot_info->Framebuffer.Width; x++) {
            put_pixel(&boot_info->Framebuffer, fb_base, x, y, black);
        }
    }

    draw_string(&boot_info->Framebuffer, fb_base, text, start_x, start_y, white, black);

    // Halt
    while (1) {
        CPU_HALT();
    }
}