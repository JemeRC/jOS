// File: ./src/kernel/drivers/fb.c
// ==============================================================================
// jOS Linear Framebuffer Driver Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Writes directly to video RAM mapped through the kernel's Higher
//              Half Direct Map (HHDM). Supports both 32-bit (RGBX/BGRX) and
//              24-bit (RGB/BGR) pixel layouts with alignment-safe fast paths.
// ==============================================================================

#include <drivers/fb.h>
#include <drivers/font8x8.h>


// ==============================================================================
// 0. INTERNAL DRIVER STATE
// ==============================================================================
// Storing these values statically inside the kernel's .bss ensures the display
// continues working even after temporary bootloader memory is reclaimed.

// Local copy of the bootloader-provided geometry, pitch, depth, and pixel format.
static FrameBuffer g_fb;

// Virtual address of pixel (0, 0), computed as (HhdmOffset + BaseAddress).
static UINT64      g_fb_base  = 0;

// Initialization guard (1 once validated and ready, 0 otherwise).
static int         g_fb_ready = 0;


// ==============================================================================
// 1. COLOR CONVERSION HELPERS
// ==============================================================================

// Translates a canonical 0x00RRGGBB color into the 32-bit word expected in VRAM.
// On little-endian CPUs, the lowest byte of a UINT32 is stored at the lowest
// memory address, so byte order determines whether channels must be swapped.
static inline UINT32 pack_color32(UINT32 color) {
    // RGBX32 requires bytes ordered [R, G, B, 0] in memory. Repack them so R
    // sits in the lowest byte (bits 7..0) and B sits in bits 23..16.
    if (g_fb.Format == FB_FORMAT_RGBX32) {
        UINT8 r = (color >> 16) & 0xFF;
        UINT8 g = (color >> 8)  & 0xFF;
        UINT8 b = color & 0xFF;
        return (UINT32)r | ((UINT32)g << 8) | ((UINT32)b << 16);
    }

    // FB_FORMAT_BGRX32 (little-endian: [B, G, R, 0]) already matches 0x00RRGGBB;
    // simply mask off the unused top byte.
    return color & 0x00FFFFFFU;
}


// ==============================================================================
// 2. INITIALIZATION AND STATE QUERIES
// ==============================================================================

// Validates the hardware metadata reported by the bootloader and activates the
// framebuffer driver. Returns 1 on success, or 0 if the caller should fall back
// to text mode or serial-only logging.
int fb_init(const FrameBuffer* fb, UINT64 hhdm_offset) {
    // Reset readiness first so a failed re-init never leaves stale state active.
    g_fb_ready = 0;

    // Reject missing pointers or incomplete geometry (zero pitch or dimensions
    // would cause division issues or out-of-bounds memory math).
    if (!fb || fb->BaseAddress == 0 || fb->Width == 0 || fb->Height == 0 || fb->Pitch == 0) {
        return 0;
    }

    // Only packed 24-bit (3 bytes/pixel) and 32-bit (4 bytes/pixel) modes are supported.
    int rgb24 = fb->Format == FB_FORMAT_RGB24 || fb->Format == FB_FORMAT_BGR24;
    int rgb32 = fb->Format == FB_FORMAT_RGBX32 || fb->Format == FB_FORMAT_BGRX32;
    if (!((rgb24 && fb->Bpp == 24) || (rgb32 && fb->Bpp == 32)) ||
        (UINT64)fb->Width * (fb->Bpp / 8U) > fb->Pitch ||
        (UINT64)fb->Pitch * fb->Height > fb->BufferSize) {
        return 0;
    }

    // Copy the descriptor by value and compute the HHDM virtual VRAM pointer.
    // Once paging is active, the CPU cannot dereference fb->BaseAddress directly.
    g_fb      = *fb;
    g_fb_base = hhdm_offset + fb->BaseAddress;
    g_fb_ready = 1;
    return 1;
}

// Exposes internal driver readiness without allowing callers to mutate it.
int fb_is_ready(void)        { return g_fb_ready; }

// Returns horizontal pixel count when active, or 0 if no framebuffer exists.
UINT32 fb_width(void)        { return g_fb_ready ? g_fb.Width  : 0; }

// Returns vertical pixel count when active, or 0 if no framebuffer exists.
UINT32 fb_height(void)       { return g_fb_ready ? g_fb.Height : 0; }

// Exposes the built-in font dimensions so the console can compute text rows/cols.
UINT32 fb_font_width(void)   { return FONT8X8_WIDTH; }
UINT32 fb_font_height(void)  { return FONT8X8_HEIGHT; }


// ==============================================================================
// 3. PIXEL AND RECTANGLE RENDERING
// ==============================================================================

// Writes a single pixel at (x, y). Always uses Pitch (bytes per scanline) rather
// than (Width * bytes_per_pixel), because display hardware often pads row ends
// for alignment or cache-line efficiency.
void fb_put_pixel(UINT32 x, UINT32 y, UINT32 color) {
    // Ignore drawing requests when disabled or outside the visible screen bounds.
    if (!g_fb_ready || x >= g_fb.Width || y >= g_fb.Height) return;

    UINT32 bpp_bytes = g_fb.Bpp / 8;
    UINT64 offset = ((UINT64)y * g_fb.Pitch) + ((UINT64)x * bpp_bytes);

    // When the bootloader supplied a total BufferSize, refuse writes past it.
    if (g_fb.BufferSize != 0 && (offset + bpp_bytes) > g_fb.BufferSize) return;

    // Mark the VRAM pointer volatile so the compiler always emits the real write
    // to display memory instead of optimizing or reordering it away.
    volatile UINT8* pixel = (volatile UINT8*)(g_fb_base + offset);

    if (g_fb.Bpp == 32) {
        // Fast path: write all 4 bytes in one store when 4-byte aligned.
        // Checking alignment avoids strict-alignment faults on ARM64 and RISC-V.
        if (((UINT64)pixel & 3ULL) == 0) {
            *(volatile UINT32*)pixel = pack_color32(color);
        } else {
            // Safe byte-by-byte fallback for unaligned 32-bit pixel addresses.
            UINT32 packed = pack_color32(color);
            pixel[0] = (UINT8)(packed & 0xFF);
            pixel[1] = (UINT8)((packed >> 8) & 0xFF);
            pixel[2] = (UINT8)((packed >> 16) & 0xFF);
            pixel[3] = 0;
        }
    } else {
        // 24bpp modes pack three bytes tightly per pixel with no padding byte.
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

// Fills a solid rectangle starting at (x, y) with width w and height h.
// Clipping uses subtraction (Width - x) to avoid unsigned integer overflow.
void fb_fill_rect(UINT32 x, UINT32 y, UINT32 w, UINT32 h, UINT32 color) {
    if (!g_fb_ready || x >= g_fb.Width || y >= g_fb.Height) return;
    if (w > g_fb.Width - x)  w = g_fb.Width - x;
    if (h > g_fb.Height - y) h = g_fb.Height - y;

    // Fast path for 32bpp when both base address and row pitch are 4-byte aligned.
    // Packing the color once and writing 32 bits per pixel cuts loop overhead sharply.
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

    // Generic fallback for 24bpp modes or unaligned scanline pitches.
    for (UINT32 row = 0; row < h; row++) {
        for (UINT32 col = 0; col < w; col++) {
            fb_put_pixel(x + col, y + row, color);
        }
    }
}

// Clears the entire visible screen by filling from (0, 0) to (Width, Height).
void fb_clear(UINT32 color) {
    if (!g_fb_ready) return;
    fb_fill_rect(0, 0, g_fb.Width, g_fb.Height, color);
}


// ==============================================================================
// 4. BITMAP TEXT AND SCROLLING
// ==============================================================================

// Renders one 8x8 ASCII glyph at top-left pixel (x, y). Each byte in the glyph
// represents one horizontal pixel row, with bit 7 (0x80) as the leftmost pixel.
void fb_draw_char(char c, UINT32 x, UINT32 y, UINT32 fg, UINT32 bg) {
    if (!g_fb_ready) return;

    // Cast to unsigned before range checking so bytes >= 0x80 cannot become negative.
    // Non-printable characters fall back to '?' so layout stays visually predictable.
    UINT8 idx = (UINT8)c;
    if (idx < 0x20 || idx > 0x7E) idx = '?';

    const UINT8* glyph = font8x8[idx];
    for (UINT32 cy = 0; cy < FONT8X8_HEIGHT; cy++) {
        UINT8 row = glyph[cy];
        for (UINT32 cx = 0; cx < FONT8X8_WIDTH; cx++) {
            // Test the bit corresponding to column cx (MSB-first: 0x80 shifted right).
            UINT32 col = (row & (0x80U >> cx)) ? fg : bg;
            fb_put_pixel(x + cx, y + cy, col);
        }
    }
}

// Scrolls the entire framebuffer upward by the specified number of scanlines.
// Because dst < src in memory, copying forward from top to bottom is safe even
// though the source and destination regions overlap.
void fb_scroll_up(UINT32 pixels, UINT32 bg_color) {
    if (!g_fb_ready || pixels == 0) return;

    // If scrolling by at least the full height, simply clear the screen instead.
    if (pixels >= g_fb.Height) {
        fb_clear(bg_color);
        return;
    }

    UINT32 copy_rows  = g_fb.Height - pixels;
    UINT64 total_rows = (UINT64)copy_rows * g_fb.Pitch;
    UINT64 src_off    = (UINT64)pixels * g_fb.Pitch;

    // Guard against reading past reported VRAM if BufferSize is available.
    if (g_fb.BufferSize != 0 && (src_off + total_rows) > g_fb.BufferSize) {
        fb_clear(bg_color);
        return;
    }

    // Copy 32-bit words when aligned to minimize iterations over slow video RAM.
    if (g_fb.Bpp == 32 && ((g_fb_base | g_fb.Pitch) & 3ULL) == 0) {
        volatile UINT32* dst = (volatile UINT32*)g_fb_base;
        volatile UINT32* src = (volatile UINT32*)(g_fb_base + src_off);
        UINT64 words = total_rows / 4ULL;
        for (UINT64 i = 0; i < words; i++) {
            dst[i] = src[i];
        }
    } else {
        // Byte-by-byte fallback for 24bpp or unaligned buffers.
        volatile UINT8* dst = (volatile UINT8*)g_fb_base;
        volatile UINT8* src = (volatile UINT8*)(g_fb_base + src_off);
        for (UINT64 i = 0; i < total_rows; i++) {
            dst[i] = src[i];
        }
    }

    // Wipe the newly exposed strip at the bottom so stale lines do not linger.
    fb_fill_rect(0, copy_rows, g_fb.Width, pixels, bg_color);
}
