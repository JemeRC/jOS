// File: ./src/kernel/lib/console.c
// ==============================================================================
// jOS Kernel Text Console Implementation
// Target:      Architecture-agnostic (Kernel, with x86_64 VGA fallback)
// Description: Manages character-grid cursor tracking, text wrapping, control
//              characters, ANSI SGR color sequences, UTF-8 block decoding,
//              and scrolling on top of the framebuffer driver, mirroring output
//              to the serial UART.
// ==============================================================================

#include <lib/console.h>
#include <drivers/fb.h>
#include <drivers/serial.h>


// ==============================================================================
// 0. CONSOLE GRID & COLOR STATE
// ==============================================================================
#define TAB_WIDTH         4U
#define ANSI_MAX_PARAMS   8U
#define BLOCK_GLYPH       0x7FU
#define UPPER_HALF_GLYPH  0x80U
#define LOWER_HALF_GLYPH  0x81U

enum {
    ANSI_NONE = 0,
    ANSI_ESC,
    ANSI_CSI
};

enum {
    UTF8_NONE = 0,
    UTF8_E2,
    UTF8_E2_96
};

// Modern dark-terminal ANSI 16-color palette (indices 0..7 normal, 8..15 bright).
static const UINT32 g_ansi_rgb[16] = {
    0x00000000U, 0x00CD3131U, 0x000DBC79U, 0x00E5E510U,
    0x002472C8U, 0x00BC3FBCU, 0x0011A8CDU, 0x00E5E5E5U,
    0x00767676U, 0x00F14C4CU, 0x0023D18BU, 0x00F5F543U,
    0x003B8EEAU, 0x00D670D6U, 0x0029B8DBU, 0x00FFFFFFU
};

static UINT32 g_cols         = 0;
static UINT32 g_rows         = 0;
static UINT32 g_cur_col      = 0;
static UINT32 g_cur_row      = 0;

static UINT32 g_fg           = FB_COLOR_WHITE;
static UINT32 g_bg           = FB_COLOR_BLACK;

static UINT8  g_ansi_state   = ANSI_NONE;
static UINT8  g_ansi_bold    = 0;
static UINT8  g_fg_idx       = 15;
static UINT8  g_fg_is_basic  = 0;
static UINT8  g_ansi_has_val = 0;
static UINT32 g_ansi_val     = 0;
static UINT32 g_ansi_count   = 0;
static UINT32 g_ansi_params[ANSI_MAX_PARAMS];

static UINT8  g_utf8_state   = UTF8_NONE;


// ==============================================================================
// 1. LEGACY VGA TEXT MODE FALLBACK (x86_64 ONLY)
// ==============================================================================
#if defined(__x86_64__)
    #define VGA_COLS 80U
    #define VGA_ROWS 25U

    // ANSI order (0..15) -> hardware VGA 4-bit color order (R/B and Y/C swapped).
    static const UINT8 g_ansi_to_vga[16] = {
        0, 4, 2, 6, 1, 5, 3, 7,
        8, 12, 10, 14, 9, 13, 11, 15
    };

    static volatile UINT16* g_vga_buf  = 0;
    static UINT8            g_vga_attr = 0x0F;
    static UINT8            g_bg_idx   = 0;

    static void vga_sync_attr(void) {
        UINT8 fg = g_ansi_to_vga[g_fg_idx & 0x0FU];
        UINT8 bg = g_ansi_to_vga[g_bg_idx & 0x0FU];
        g_vga_attr = (UINT8)((bg << 4) | fg);
    }

    static void vga_set_bg_idx(UINT8 idx) {
        g_bg_idx = (UINT8)(idx & 0x0FU);
    }

    static UINT8 vga_nearest_color(UINT32 rgb) {
        UINT32 r = (rgb >> 16) & 0xFFU;
        UINT32 g = (rgb >> 8)  & 0xFFU;
        UINT32 b =  rgb        & 0xFFU;
        UINT32 best_idx  = 15U;
        UINT32 best_dist = 0xFFFFFFFFU;
        for (UINT32 i = 0; i < 16U; i++) {
            UINT32 cr = (g_ansi_rgb[i] >> 16) & 0xFFU;
            UINT32 cg = (g_ansi_rgb[i] >> 8)  & 0xFFU;
            UINT32 cb =  g_ansi_rgb[i]        & 0xFFU;
            UINT32 dr = (r > cr) ? (r - cr) : (cr - r);
            UINT32 dg = (g > cg) ? (g - cg) : (cg - g);
            UINT32 db = (b > cb) ? (b - cb) : (cb - b);
            UINT32 dist = dr + dg + db;
            if (dist < best_dist) {
                best_dist = dist;
                best_idx  = i;
            }
        }
        return (UINT8)best_idx;
    }

    static void vga_clear(void) {
        UINT16 blank = (UINT16)' ' | ((UINT16)g_vga_attr << 8);
        for (UINT32 i = 0; i < VGA_COLS * VGA_ROWS; i++) {
            g_vga_buf[i] = blank;
        }
    }

    static void vga_scroll_up(void) {
        for (UINT32 r = 1; r < VGA_ROWS; r++) {
            for (UINT32 c = 0; c < VGA_COLS; c++) {
                g_vga_buf[(r - 1) * VGA_COLS + c] = g_vga_buf[r * VGA_COLS + c];
            }
        }
        UINT16 blank = (UINT16)' ' | ((UINT16)g_vga_attr << 8);
        for (UINT32 c = 0; c < VGA_COLS; c++) {
            g_vga_buf[(VGA_ROWS - 1) * VGA_COLS + c] = blank;
        }
    }
#else
    static void vga_sync_attr(void) {}
    static void vga_set_bg_idx(UINT8 idx) { (void)idx; }
#endif


// ==============================================================================
// 2. INTERNAL SCREEN & ANSI SGR HELPERS
// ==============================================================================
static void ansi_apply_sgr(const UINT32* params, UINT32 count) {
    for (UINT32 i = 0; i < count; i++) {
        UINT32 p = params[i];
        if (p == 0U) {
            g_ansi_bold   = 0;
            g_fg_is_basic = 0;
            g_fg_idx      = 15;
            g_fg          = FB_COLOR_WHITE;
            g_bg          = FB_COLOR_BLACK;
            vga_set_bg_idx(0);
        } else if (p == 1U) {
            g_ansi_bold = 1;
            if (g_fg_is_basic && g_fg_idx < 8U) {
                g_fg_idx = (UINT8)(g_fg_idx + 8U);
                g_fg = g_ansi_rgb[g_fg_idx];
            }
        } else if (p == 2U || p == 22U) {
            g_ansi_bold = 0;
            if (g_fg_is_basic && g_fg_idx >= 8U) {
                g_fg_idx = (UINT8)(g_fg_idx - 8U);
                g_fg = g_ansi_rgb[g_fg_idx];
            }
        } else if (p >= 30U && p <= 37U) {
            g_fg_is_basic = 1;
            g_fg_idx = (UINT8)((p - 30U) + (g_ansi_bold ? 8U : 0U));
            g_fg = g_ansi_rgb[g_fg_idx];
        } else if (p == 39U) {
            g_fg_is_basic = 0;
            g_fg_idx      = 15;
            g_fg          = FB_COLOR_WHITE;
        } else if (p >= 40U && p <= 47U) {
            UINT8 idx = (UINT8)(p - 40U);
            vga_set_bg_idx(idx);
            g_bg = g_ansi_rgb[idx];
        } else if (p == 49U) {
            vga_set_bg_idx(0);
            g_bg = FB_COLOR_BLACK;
        } else if (p >= 90U && p <= 97U) {
            g_fg_is_basic = 0;
            g_fg_idx = (UINT8)(p - 90U + 8U);
            g_fg = g_ansi_rgb[g_fg_idx];
        } else if (p >= 100U && p <= 107U) {
            UINT8 idx = (UINT8)(p - 100U + 8U);
            vga_set_bg_idx(idx);
            g_bg = g_ansi_rgb[idx];
        }
    }
    vga_sync_attr();
}

static void screen_newline(void) {
    g_cur_col = 0;
    g_cur_row++;
    if (g_rows == 0 || g_cur_row < g_rows) return;

    if (fb_is_ready()) {
        fb_scroll_up(fb_font_height(), g_bg);
        g_cur_row = g_rows - 1;
    }
#if defined(__x86_64__)
    else if (g_vga_buf) {
        vga_scroll_up();
        g_cur_row = VGA_ROWS - 1;
    }
#endif
}

static void screen_put_at(UINT8 c, UINT32 col, UINT32 row) {
    if (fb_is_ready()) {
        fb_draw_char((char)c, col * fb_font_width(), row * fb_font_height(), g_fg, g_bg);
    }
#if defined(__x86_64__)
    else if (g_vga_buf) {
        UINT8 vga_ch = c;
        if (c == BLOCK_GLYPH)           vga_ch = 0xDBU;
        else if (c == UPPER_HALF_GLYPH) vga_ch = 0xDFU;
        else if (c == LOWER_HALF_GLYPH) vga_ch = 0xDCU;
        g_vga_buf[row * VGA_COLS + col] = (UINT16)vga_ch | ((UINT16)g_vga_attr << 8);
    }
#endif
}


// ==============================================================================
// 3. INITIALIZATION AND STATE CONTROL
// ==============================================================================
void console_init(const BootInfo* boot_info) {
    g_cur_col      = 0;
    g_cur_row      = 0;
    g_fg           = FB_COLOR_WHITE;
    g_bg           = FB_COLOR_BLACK;
    g_ansi_state   = ANSI_NONE;
    g_ansi_bold    = 0;
    g_fg_idx       = 15;
    g_fg_is_basic  = 0;
    g_ansi_has_val = 0;
    g_ansi_val     = 0;
    g_ansi_count   = 0;
    g_utf8_state   = UTF8_NONE;
    vga_set_bg_idx(0);
    vga_sync_attr();

    if (!boot_info) return;

    serial_init(boot_info->HhdmOffset);

    if (fb_init(&boot_info->Framebuffer, boot_info->HhdmOffset)) {
        g_cols = fb_width() / fb_font_width();
        g_rows = fb_height() / fb_font_height();
        console_clear();
        return;
    }

#if defined(__x86_64__)
    g_vga_buf = (volatile UINT16*)(boot_info->HhdmOffset + 0xB8000ULL);
    g_cols    = VGA_COLS;
    g_rows    = VGA_ROWS;
    console_clear();
#else
    g_cols = 0;
    g_rows = 0;
#endif
}

void console_clear(void) {
    g_cur_col = 0;
    g_cur_row = 0;
    if (fb_is_ready()) {
        fb_clear(g_bg);
    }
#if defined(__x86_64__)
    else if (g_vga_buf) {
        vga_clear();
    }
#endif
}

void console_set_color(UINT32 fg, UINT32 bg) {
    g_fg          = fg;
    g_bg          = bg;
    g_ansi_bold   = 0;
    g_fg_is_basic = 0;
#if defined(__x86_64__)
    g_fg_idx = vga_nearest_color(fg);
    vga_set_bg_idx(vga_nearest_color(bg));
    vga_sync_attr();
#endif
}


// ==============================================================================
// 4. CHARACTER AND STRING OUTPUT
// ==============================================================================
static void screen_putc(char c) {
    if (g_cols == 0 || g_rows == 0) return;

    UINT8 uc = (UINT8)c;
    if (g_ansi_state == ANSI_ESC) {
        if (uc == '[') {
            g_ansi_state   = ANSI_CSI;
            g_ansi_val     = 0;
            g_ansi_has_val = 0;
            g_ansi_count   = 0;
            return;
        }
        if (uc == 0x1BU) return;
        g_ansi_state = ANSI_NONE;
    } else if (g_ansi_state == ANSI_CSI) {
        if (uc >= '0' && uc <= '9') {
            if (g_ansi_val < 1000U) {
                g_ansi_val = g_ansi_val * 10U + (UINT32)(uc - '0');
            }
            g_ansi_has_val = 1;
            return;
        }
        if (uc == ';') {
            if (g_ansi_count < ANSI_MAX_PARAMS) {
                g_ansi_params[g_ansi_count++] = g_ansi_has_val ? g_ansi_val : 0U;
            }
            g_ansi_val     = 0;
            g_ansi_has_val = 0;
            return;
        }
        if (uc >= 0x40U && uc <= 0x7EU) {
            if (uc == 'm') {
                if (g_ansi_count == 0U && !g_ansi_has_val) {
                    g_ansi_params[g_ansi_count++] = 0U;
                } else if (g_ansi_count < ANSI_MAX_PARAMS) {
                    g_ansi_params[g_ansi_count++] = g_ansi_has_val ? g_ansi_val : 0U;
                }
                ansi_apply_sgr(g_ansi_params, g_ansi_count);
            }
            g_ansi_state = ANSI_NONE;
            return;
        }
        if (uc == 0x1BU) {
            g_ansi_state = ANSI_ESC;
            return;
        }
        if (uc >= 0x20U) return;
        g_ansi_state = ANSI_NONE;
    } else if (uc == 0x1BU) {
        g_utf8_state = UTF8_NONE;
        g_ansi_state = ANSI_ESC;
        return;
    }

    // Minimal UTF-8 decode for U+2580 ('▀'), U+2584 ('▄'), and U+2588 ('█').
    if (g_utf8_state == UTF8_E2) {
        if (uc == 0x96U) {
            g_utf8_state = UTF8_E2_96;
            return;
        }
        if (uc == 0xE2U) return;
        g_utf8_state = UTF8_NONE;
    } else if (g_utf8_state == UTF8_E2_96) {
        g_utf8_state = UTF8_NONE;
        if (uc == 0x80U || uc == 0x84U || uc == 0x88U) {
            UINT8 glyph = BLOCK_GLYPH;
            if (uc == 0x80U)      glyph = UPPER_HALF_GLYPH;
            else if (uc == 0x84U) glyph = LOWER_HALF_GLYPH;
            if (g_cur_col >= g_cols) {
                screen_newline();
            }
            screen_put_at(glyph, g_cur_col, g_cur_row);
            g_cur_col++;
            return;
        }
        if (uc == 0xE2U) {
            g_utf8_state = UTF8_E2;
            return;
        }
        if (uc >= 0x80U && uc <= 0xBFU) return;
    } else if (uc == 0xE2U) {
        g_utf8_state = UTF8_E2;
        return;
    }

    if (c == '\r') {
        g_cur_col = 0;
        return;
    }
    if (c == '\n') {
        screen_newline();
        return;
    }
    if (c == '\b') {
        if (g_cur_col) g_cur_col--;
        else if (g_cur_row) {
            g_cur_row--;
            g_cur_col = g_cols - 1U;
        }
        return;
    }
    if (c == '\t') {
        UINT32 spaces = TAB_WIDTH - (g_cur_col % TAB_WIDTH);
        for (UINT32 i = 0; i < spaces; i++) {
            screen_putc(' ');
        }
        return;
    }

    if (g_cur_col >= g_cols) {
        screen_newline();
    }
    screen_put_at((UINT8)c, g_cur_col, g_cur_row);
    g_cur_col++;
}

void console_putc(char c) {
    serial_putc(c);
    screen_putc(c);
}

void console_puts(const char* str) {
    if (!str) return;
    while (*str) {
        console_putc(*str++);
    }
}