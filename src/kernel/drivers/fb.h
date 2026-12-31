// File: ./src/kernel/drivers/fb.h
// ==============================================================================
// jOS Linear Framebuffer Driver Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the color constants and public drawing interface used
//              to render pixels, rectangles, text glyphs, and scrolling regions
//              directly into the linear framebuffer handed off by the bootloader.
// ==============================================================================

#ifndef FB_H
#define FB_H

#include <bootinfo.h>


// ==============================================================================
// 0. CANONICAL COLOR PALETTE
// ==============================================================================
// The driver exposes colors in a single hardware-independent 0x00RRGGBB format
// (top byte unused, then Red, Green, Blue). The implementation converts each
// color internally to match the framebuffer's actual byte order in VRAM.

// Solid black (all color channels off).
#define FB_COLOR_BLACK   0x00000000U

// Full-brightness white (all color channels at maximum intensity).
#define FB_COLOR_WHITE   0x00FFFFFFU

// Light neutral gray, useful for dividers and secondary log messages.
#define FB_COLOR_GRAY    0x00AAAAAAU

// Bright red, typically reserved for error banners and panic screens.
#define FB_COLOR_RED     0x00FF5555U

// Bright green, used for successful boot and smoke-test status lines.
#define FB_COLOR_GREEN   0x0055FF55U

// Bright yellow, suited for warnings or highlighted diagnostics.
#define FB_COLOR_YELLOW  0x00FFFF55U

// Bright cyan, used to visually separate summary totals and addresses.
#define FB_COLOR_CYAN    0x0055FFFFU


// ==============================================================================
// 1. INITIALIZATION AND STATE QUERIES
// ==============================================================================
// Because the driver stores its own copy of the framebuffer configuration, the
// rest of the kernel never has to keep referencing bootloader-owned memory.

// Validates the framebuffer descriptor and converts its physical base address
// into a virtual HHDM address. Returns 1 on success, or 0 if unusable.
int fb_init(const FrameBuffer* fb, UINT64 hhdm_offset);

// Returns 1 if fb_init() succeeded and drawing calls are safe to issue.
int    fb_is_ready(void);

// Returns the horizontal resolution in pixels (0 if uninitialized).
UINT32 fb_width(void);

// Returns the vertical resolution in pixels (0 if uninitialized).
UINT32 fb_height(void);

// Returns the pixel width of one glyph from the built-in bitmap font (8 px).
UINT32 fb_font_width(void);

// Returns the pixel height of one glyph from the built-in bitmap font (16 px).
UINT32 fb_font_height(void);


// ==============================================================================
// 2. DRAWING PRIMITIVES
// ==============================================================================
// All coordinates use a top-left screen origin: (0, 0) is the first pixel on
// the top row, x increases rightward, and y increases downward.

// Plots a single pixel at (x, y) using canonical 0x00RRGGBB color.
void fb_put_pixel(UINT32 x, UINT32 y, UINT32 color);

// Fills a solid w-by-h rectangle starting at (x, y), clipped to screen bounds.
void fb_fill_rect(UINT32 x, UINT32 y, UINT32 w, UINT32 h, UINT32 color);

// Paints the entire visible screen with a single solid color.
void fb_clear(UINT32 color);

// Draws one character bitmap (ASCII 0x20..0x7E or full-block 0x7F) at (x, y)
// with foreground and background colors.
void fb_draw_char(char c, UINT32 x, UINT32 y, UINT32 fg, UINT32 bg);

// Shifts the screen contents upward by the given number of pixel rows and fills
// the newly exposed bottom strip with bg_color.
void fb_scroll_up(UINT32 pixels, UINT32 bg_color);

#endif