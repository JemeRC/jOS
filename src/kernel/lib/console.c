// File: ./src/kernel/lib/console.c
// ==============================================================================
// jOS Kernel Text Console Implementation
// Target:      Architecture-agnostic (Kernel, with x86_64 VGA fallback)
// Description: Manages character-grid cursor tracking, text wrapping, control
//              characters, and scrolling on top of the framebuffer driver,
//              mirroring every character to the serial UART for host logging.
// ==============================================================================

#include <lib/console.h>
#include <drivers/fb.h>
#include <drivers/serial.h>


// ==============================================================================
// 0. CONSOLE GRID STATE
// ==============================================================================
// The screen is treated as a monospaced grid of (g_cols x g_rows) character
// cells, regardless of whether pixels are drawn by software (framebuffer) or
// by hardware (legacy VGA text mode).

// Number of spaces per horizontal tab stop ('\t').
#define TAB_WIDTH 4U

// Grid dimensions in characters (0x0 means serial-only headless mode).
static UINT32 g_cols    = 0;
static UINT32 g_rows    = 0;

// Current cursor cell coordinates (top-left origin: column 0, row 0).
static UINT32 g_cur_col = 0;
static UINT32 g_cur_row = 0;

// Active foreground and background colors for framebuffer glyph rendering.
static UINT32 g_fg      = FB_COLOR_WHITE;
static UINT32 g_bg      = FB_COLOR_BLACK;


// ==============================================================================
// 1. LEGACY VGA TEXT MODE FALLBACK (x86_64 ONLY)
// ==============================================================================
// When booting a legacy PC via BIOS without a VBE graphics mode, hardware still
// provides an 80x25 character buffer at physical address 0xB8000. Each cell
// occupies 2 bytes: [ASCII character, attribute byte (4-bit bg | 4-bit fg)].

#if defined(__x86_64__)
    #define VGA_COLS 80U
    #define VGA_ROWS 25U

    // HHDM-mapped pointer to VGA text memory ('volatile' forces real MMIO writes).
    static volatile UINT16* g_vga_buf  = 0;

    // Fixed VGA color attribute: 0x0F = bright white text on black background.
    static UINT8            g_vga_attr = 0x0F;

    // Fills all 80x25 VGA cells with blank spaces using the default attribute.
    static void vga_clear(void) {
        UINT16 blank = (UINT16)' ' | ((UINT16)g_vga_attr << 8);
        for (UINT32 i = 0; i < VGA_COLS * VGA_ROWS; i++) {
            g_vga_buf[i] = blank;
        }
    }

    // Moves rows 1..24 up by one line and clears the vacated bottom row (row 24).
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
#endif


// ==============================================================================
// 2. INTERNAL SCREEN HELPERS
// ==============================================================================

// Advances the cursor to column 0 of the next row, scrolling the active video
// backend up by one text line if the cursor moved past the bottom edge.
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

// Draws one printable character directly into character cell (col, row),
// translating cell indices into pixel coordinates for the framebuffer backend.
static void screen_put_at(char c, UINT32 col, UINT32 row) {
    if (fb_is_ready()) {
        fb_draw_char(c, col * fb_font_width(), row * fb_font_height(), g_fg, g_bg);
    }
#if defined(__x86_64__)
    else if (g_vga_buf) {
        g_vga_buf[row * VGA_COLS + col] = (UINT16)(UINT8)c | ((UINT16)g_vga_attr << 8);
    }
#endif
}


// ==============================================================================
// 3. INITIALIZATION AND STATE CONTROL
// ==============================================================================

// Brings up console output in order of reliability: serial UART first, then
// graphical framebuffer, and finally legacy VGA text mode on x86_64.
void console_init(const BootInfo* boot_info) {
    g_cur_col = 0;
    g_cur_row = 0;
    g_fg      = FB_COLOR_WHITE;
    g_bg      = FB_COLOR_BLACK;

    if (!boot_info) return;

    // 1. Initialize serial first so boot logs still work if no screen is valid.
    serial_init(boot_info->HhdmOffset);

    // 2. Attempt to attach the graphical linear framebuffer backend.
    if (fb_init(&boot_info->Framebuffer, boot_info->HhdmOffset)) {
        // Compute how many full 8x8 character cells fit horizontally and vertically.
        g_cols = fb_width() / fb_font_width();
        g_rows = fb_height() / fb_font_height();
        console_clear();
        return;
    }

#if defined(__x86_64__)
    // 3. Fall back to legacy VGA text mode on x86_64 (BIOS boot without VBE).
    // Physical address 0xB8000 is accessed through HHDM so paging remains happy.
    g_vga_buf = (volatile UINT16*)(boot_info->HhdmOffset + 0xB8000ULL);
    g_cols    = VGA_COLS;
    g_rows    = VGA_ROWS;
    console_clear();
#else
    // Headless mode on non-x86 platforms without a framebuffer (serial-only).
    g_cols = 0;
    g_rows = 0;
#endif
}

// Clears the active screen backend and returns the cursor to the top-left corner.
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

// Updates the foreground and background colors used for subsequent text writes.
// Note: legacy VGA text mode keeps its fixed bright-white-on-black attribute.
void console_set_color(UINT32 fg, UINT32 bg) {
    g_fg = fg;
    g_bg = bg;
}


// ==============================================================================
// 4. CHARACTER AND STRING OUTPUT
// ==============================================================================

// Outputs one character to serial unconditionally, then updates the on-screen
// text grid if a video backend is active. Handles basic terminal control codes.
void console_putc(char c) {
    // Always mirror to serial so host debug logs match screen output verbatim.
    serial_putc(c);

    // Nothing further to draw when running in serial-only (0x0 grid) mode.
    if (g_cols == 0 || g_rows == 0) return;

    // Carriage return: rewind cursor to the start of the current line.
    if (c == '\r') {
        g_cur_col = 0;
        return;
    }

    // Line feed: move to the next line (scrolling if already at the bottom).
    if (c == '\n') {
        screen_newline();
        return;
    }

    // Backspace: step left one column (if not at margin) and erase that cell.
    if (c == '\b') {
        if (g_cur_col > 0) {
            g_cur_col--;
            screen_put_at(' ', g_cur_col, g_cur_row);
        }
        return;
    }

    // Tab: expand into enough spaces to reach the next TAB_WIDTH column boundary.
    if (c == '\t') {
        UINT32 spaces = TAB_WIDTH - (g_cur_col % TAB_WIDTH);
        for (UINT32 i = 0; i < spaces; i++) {
            console_putc(' ');
        }
        return;
    }

    // Wrap automatically to the next row before drawing if past the right edge.
    if (g_cur_col >= g_cols) {
        screen_newline();
    }
    screen_put_at(c, g_cur_col, g_cur_row);
    g_cur_col++;
}

// Writes a null-terminated C string character by character, ignoring NULL.
void console_puts(const char* str) {
    if (!str) return;
    while (*str) {
        console_putc(*str++);
    }
}