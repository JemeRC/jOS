#include "bootinfo.h"

// ==============================================================================
// ARCHITECTURE-SPECIFIC MACROS
// ==============================================================================

#if defined(__aarch64__)
    #define CPU_HALT() __asm__ __volatile__("wfi")
#elif defined(__x86_64__) || defined(__i386__)
    #define CPU_HALT() __asm__ __volatile__("hlt")
#elif defined(__riscv) || defined(__riscv__)
    #define CPU_HALT() __asm__ __volatile__("wfi")
#endif


// Font minimal 8x8. Pentru a menține codul scurt, am inclus doar caracterele necesare 
// pentru mesajul "Kernel Loaded Succesfully". 
// În viitor, vei vrea să incluzi un fișier separat de tip `font8x8.h` cu tot setul ASCII.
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

// Funcție inteligentă pentru desenat pixeli care respectă Bpp (24 sau 32 biți)
void put_pixel(FrameBuffer* fb, UINT32 x, UINT32 y, UINT32 color) {
    if (x >= fb->Width || y >= fb->Height) return;

    UINT32 bytes_per_pixel = fb->Bpp / 8;
    
    // Corectăm dinamic 'Pitch' dacă bootloaderul l-a trimis în pixeli (cum era în UEFI) 
    // în loc de octeți (cum cere bootinfo.h).
    UINT32 actual_pitch = fb->Pitch;
    if (actual_pitch < fb->Width * bytes_per_pixel) {
         actual_pitch *= bytes_per_pixel; 
    }

    // Calculăm offset-ul exact în memorie
    UINT32 byte_offset = (y * actual_pitch) + (x * bytes_per_pixel);
    UINT8* pixel = (UINT8*)(fb->BaseAddress + byte_offset);

    if (fb->Bpp == 32) {
        *(volatile UINT32*)pixel = color;
    } else if (fb->Bpp == 24) {
        ((volatile UINT8*)pixel)[0] = color & 0xFF;         // Blue
        ((volatile UINT8*)pixel)[1] = (color >> 8) & 0xFF;  // Green
        ((volatile UINT8*)pixel)[2] = (color >> 16) & 0xFF; // Red
    }
}

// Funcție pentru a desena un caracter 8x8
void draw_char(FrameBuffer* fb, char c, UINT32 x, UINT32 y, UINT32 fg_color, UINT32 bg_color) {
    const UINT8* glyph = font[(UINT8)c];

    for (int cy = 0; cy < 8; cy++) {
        for (int cx = 0; cx < 8; cx++) {
            // Verificăm dacă bitul curent din linia fontului este activ (1) sau inactiv (0)
            if (glyph[cy] & (0x80 >> cx)) { // Parcurgem biții de la stânga la dreapta
                put_pixel(fb, x + cx, y + cy, fg_color);
            } else {
                put_pixel(fb, x + cx, y + cy, bg_color);
            }
        }
    }
}

// Funcție pentru a printa un string
void draw_string(FrameBuffer* fb, const char* str, UINT32 x, UINT32 y, UINT32 fg_color, UINT32 bg_color) {
    UINT32 current_x = x;
    while (*str) {
        draw_char(fb, *str, current_x, y, fg_color, bg_color);
        current_x += 8; // Trecem la următorul caracter (lat de 8 pixeli)
        str++;
    }
}

// ------------------------------------------------------------------------------
// ENTRY POINT-UL KERNELULUI (_start)
// ------------------------------------------------------------------------------
void _start(BootInfo* boot_info) {
    const char* text = "Kernel Loaded Succesfully";
    
    if (boot_info->Framebuffer.BaseAddress == 0 || boot_info->Framebuffer.Bpp == 0) {
            #if defined(__aarch64__) || defined(_M_ARM64)
            // Sistemul ARM nu are VGA. Oprim procesorul complet.
            while(1) CPU_HALT();
        #else
            // Fallback doar pentru arhitecturile x86 care suportă VGA legacy
            UINT8* vga = (UINT8*)0xB8000;
            for (int i = 0; i < 80 * 25 * 2; i += 2) {
                vga[i] = ' ';
                vga[i+1] = 0x0F; 
            }
            UINT32 offset = (12 * 80 + 27) * 2;
            while (*text) {
                vga[offset++] = *text++;
                vga[offset++] = 0x0F; 
            }
            while (1) CPU_HALT();
        #endif
    }

    // Dacă ajungem aici, avem un Framebuffer grafic valid (UEFI sau BIOS VBE)
    UINT32 white = 0x00FFFFFF;
    UINT32 black = 0x00000000;
    
    UINT32 text_width = 25 * 8; 
    UINT32 text_height = 8;     

    UINT32 start_x = (boot_info->Framebuffer.Width - text_width) / 2;
    UINT32 start_y = (boot_info->Framebuffer.Height - text_height) / 2;

    // Curățăm ecranul folosind logica respectuoasă față de Bpp
    for (UINT32 y = 0; y < boot_info->Framebuffer.Height; y++) {
        for (UINT32 x = 0; x < boot_info->Framebuffer.Width; x++) {
            put_pixel(&boot_info->Framebuffer, x, y, black);
        }
    }

    // Afișăm textul
    draw_string(&boot_info->Framebuffer, text, start_x, start_y, white, black);

    // Halt
    while (1) {
        CPU_HALT();
    }
}