// File: ./src/kernel/drivers/fb.c
// ==============================================================================
// jOS Linear Framebuffer Driver Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Writes directly to video RAM mapped through the kernel's Higher
//              Half Direct Map (HHDM). Supports both 32-bit (RGBX/BGRX) and
//              24-bit (RGB/BGR) pixel layouts with alignment-safe fast paths.
// ==============================================================================

#include <drivers/fb.h>
#include <drivers/font8x16.h>


// ==============================================================================
// 0. INTERNAL DRIVER STATE
// ==============================================================================
static FrameBuffer g_fb;
static UINT64      g_fb_base  = 0;
static int         g_fb_ready = 0;


// ==============================================================================
// 1. COLOR CONVERSION HELPERS
// ==============================================================================
static inline UINT32 pack_color32(UINT32 color) {
    if (g_fb.Format == FB_FORMAT_RGBX32) {
        UINT8 r = (color >> 16) & 0xFF;
        UINT8 g = (color >> 8)  & 0xFF;
        UINT8 b = color & 0xFF;
        return (UINT32)r | ((UINT32)g << 8) | ((UINT32)b << 16);
    }
    return color & 0x00FFFFFFU;
}


// ==============================================================================
// 2. INITIALIZATION AND STATE QUERIES
// ==============================================================================
int fb_init(const FrameBuffer* fb, UINT64 hhdm_offset) {
    g_fb_ready = 0;

    if (!fb || fb->BaseAddress == 0 || fb->Width == 0 || fb->Height == 0 || fb->Pitch == 0) {
        return 0;
    }

    int rgb24 = fb->Format == FB_FORMAT_RGB24 || fb->Format == FB_FORMAT_BGR24;
    int rgb32 = fb->Format == FB_FORMAT_RGBX32 || fb->Format == FB_FORMAT_BGRX32;
    if (!((rgb24 && fb->Bpp == 24) || (rgb32 && fb->Bpp == 32)) ||
        (UINT64)fb->Width * (fb->Bpp / 8U) > fb->Pitch ||
        (UINT64)fb->Pitch * fb->Height > fb->BufferSize) {
        return 0;
    }

    g_fb       = *fb;
    g_fb_base  = hhdm_offset + fb->BaseAddress;
    g_fb_ready = 1;
    return 1;
}

int    fb_is_ready(void)    { return g_fb_ready; }
UINT32 fb_width(void)       { return g_fb_ready ? g_fb.Width  : 0; }
UINT32 fb_height(void)      { return g_fb_ready ? g_fb.Height : 0; }
UINT32 fb_font_width(void)  { return FONT8X16_WIDTH; }
UINT32 fb_font_height(void) { return FONT8X16_HEIGHT; }


// ==============================================================================
// 3. PIXEL AND RECTANGLE RENDERING
// ==============================================================================
void fb_put_pixel(UINT32 x, UINT32 y, UINT32 color) {
    if (!g_fb_ready || x >= g_fb.Width || y >= g_fb.Height) return;

    UINT32 bpp_bytes = g_fb.Bpp / 8;
    UINT64 offset = ((UINT64)y * g_fb.Pitch) + ((UINT64)x * bpp_bytes);

    if (g_fb.BufferSize != 0 && (offset + bpp_bytes) > g_fb.BufferSize) return;

    volatile UINT8* pixel = (volatile UINT8*)(g_fb_base + offset);

    if (g_fb.Bpp == 32) {
        if (((UINT64)pixel & 3ULL) == 0) {
            *(volatile UINT32*)pixel = pack_color32(color);
        } else {
            UINT32 packed = pack_color32(color);
            pixel[0] = (UINT8)(packed & 0xFF);
            pixel[1] = (UINT8)((packed >> 8) & 0xFF);
            pixel[2] = (UINT8)((packed >> 16) & 0xFF);
            pixel[3] = 0;
        }
    } else {
        UINT8 r = (color >> 16) & 0xFF;
        UINT8 g = (color >> 8)  & 0xFF;
        UINT8 b = color & 0xFF;
        if (g_fb.Format == FB_FORMAT_RGB24) {
            pixel[0] = r;
            pixel[1] = g;
            pixel[2] = b;
        } else {
            pixel[0] = b;
            pixel[1] = g;
            pixel[2] = r;
        }
    }
}

void fb_fill_rect(UINT32 x, UINT32 y, UINT32 w, UINT32 h, UINT32 color) {
    if (!g_fb_ready || x >= g_fb.Width || y >= g_fb.Height) return;
    if (w > g_fb.Width - x)  w = g_fb.Width - x;
    if (h > g_fb.Height - y) h = g_fb.Height - y;

    if (g_fb.Bpp == 32 && ((g_fb_base | g_fb.Pitch) & 3ULL) == 0) {
        UINT32 packed = pack_color32(color);
        for (UINT32 row = 0; row < h; row++) {
            UINT64 offset = ((UINT64)(y + row) * g_fb.Pitch) + ((UINT64)x * 4ULL);
            if (g_fb.BufferSize != 0 && (offset + ((UINT64)w * 4ULL)) > g_fb.BufferSize) break;
            volatile UINT32* dst = (volatile UINT32*)(g_fb_base + offset);
            for (UINT32 col = 0; col < w; col++) {
                dst[col] = packed;
            }
        }
        return;
    }

    for (UINT32 row = 0; row < h; row++) {
        for (UINT32 col = 0; col < w; col++) {
            fb_put_pixel(x + col, y + row, color);
        }
    }
}

void fb_clear(UINT32 color) {
    if (!g_fb_ready) return;
    fb_fill_rect(0, 0, g_fb.Width, g_fb.Height, color);
}


// ==============================================================================
// 4. BITMAP TEXT AND SCROLLING
// ==============================================================================

// Renders one 8x16 glyph (ASCII 0x20..0x7E or full-block 0x7F) at top-left
// pixel (x, y). Each byte represents one scanline, MSB-first (0x80 = left).
void fb_draw_char(char c, UINT32 x, UINT32 y, UINT32 fg, UINT32 bg) {
    if (!g_fb_ready || x >= g_fb.Width || y >= g_fb.Height) return;

    UINT8 idx = (UINT8)c;
    if (idx < 0x20U || idx > 0x81U) idx = '?';

    const UINT8* glyph = font8x16[idx];

    if (g_fb.Bpp == 32 && ((g_fb_base | g_fb.Pitch) & 3ULL) == 0) {
        UINT32 draw_w = FONT8X16_WIDTH;
        UINT32 draw_h = FONT8X16_HEIGHT;
        if (draw_w > g_fb.Width - x)  draw_w = g_fb.Width - x;
        if (draw_h > g_fb.Height - y) draw_h = g_fb.Height - y;

        UINT32 fg_packed = pack_color32(fg);
        UINT32 bg_packed = pack_color32(bg);
        for (UINT32 cy = 0; cy < draw_h; cy++) {
            UINT64 offset = ((UINT64)(y + cy) * g_fb.Pitch) + ((UINT64)x * 4ULL);
            if (g_fb.BufferSize != 0 && (offset + ((UINT64)draw_w * 4ULL)) > g_fb.BufferSize) break;
            volatile UINT32* dst = (volatile UINT32*)(g_fb_base + offset);
            UINT8 row = glyph[cy];
            for (UINT32 cx = 0; cx < draw_w; cx++) {
                dst[cx] = (row & (0x80U >> cx)) ? fg_packed : bg_packed;
            }
        }
        return;
    }

    for (UINT32 cy = 0; cy < FONT8X16_HEIGHT; cy++) {
        UINT8 row = glyph[cy];
        for (UINT32 cx = 0; cx < FONT8X16_WIDTH; cx++) {
            UINT32 col = (row & (0x80U >> cx)) ? fg : bg;
            fb_put_pixel(x + cx, y + cy, col);
        }
    }
}

void fb_scroll_up(UINT32 pixels, UINT32 bg_color) {
    if (!g_fb_ready || pixels == 0) return;

    if (pixels >= g_fb.Height) {
        fb_clear(bg_color);
        return;
    }

    UINT32 copy_rows  = g_fb.Height - pixels;
    UINT64 total_rows = (UINT64)copy_rows * g_fb.Pitch;
    UINT64 src_off    = (UINT64)pixels * g_fb.Pitch;

    if (g_fb.BufferSize != 0 && (src_off + total_rows) > g_fb.BufferSize) {
        fb_clear(bg_color);
        return;
    }

    if (g_fb.Bpp == 32 && ((g_fb_base | g_fb.Pitch) & 3ULL) == 0) {
        volatile UINT32* dst = (volatile UINT32*)g_fb_base;
        volatile UINT32* src = (volatile UINT32*)(g_fb_base + src_off);
        UINT64 words = total_rows / 4ULL;
        for (UINT64 i = 0; i < words; i++) {
            dst[i] = src[i];
        }
    } else {
        volatile UINT8* dst = (volatile UINT8*)g_fb_base;
        volatile UINT8* src = (volatile UINT8*)(g_fb_base + src_off);
        for (UINT64 i = 0; i < total_rows; i++) {
            dst[i] = src[i];
        }
    }

    fb_fill_rect(0, copy_rows, g_fb.Width, pixels, bg_color);
}