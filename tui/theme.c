#include <curses.h>
#include <langinfo.h>
#include <string.h>
#include "theme.h"

int theme_utf8;

typedef struct {
    unsigned rgb;   // 0xRRGGBB, mapped to nearest xterm-256 index
    short basic;    // fallback for 8/16-color terminals
} Color;

// Palette shared with the GUI (gui/theme.*).
static const Color c_bg      = { 0x1e1e2e, COLOR_BLACK };
static const Color c_panel   = { 0x252836, COLOR_BLACK };
static const Color c_text    = { 0xe0e0e0, COLOR_WHITE };
static const Color c_dim     = { 0x8a919c, COLOR_WHITE };
static const Color c_accent  = { 0x7aa2f7, COLOR_CYAN };
static const Color c_sel     = { 0x3b4261, COLOR_BLUE };
static const Color c_ok      = { 0x4caf50, COLOR_GREEN };
static const Color c_warn    = { 0xff9800, COLOR_YELLOW };
static const Color c_err     = { 0xf44336, COLOR_RED };
static const Color c_danger  = { 0x5c1f24, COLOR_RED };
static const Color c_white   = { 0xffffff, COLOR_WHITE };
static const Color c_none    = { 0x2b2f3a, COLOR_BLACK };

static const Color c_cells[DC_ScanClass_eCount] = {
    { 0x5c6370, COLOR_BLACK },   // < 5 ms
    { 0x8a919c, COLOR_WHITE },   // < 20 ms
    { 0xc0c5ce, COLOR_WHITE },   // < 50 ms
    { 0x4caf50, COLOR_GREEN },   // < 150 ms
    { 0xff9800, COLOR_YELLOW },  // < 500 ms
    { 0xf44336, COLOR_RED },     // >= 500 ms
    { 0x2196f3, COLOR_BLUE },    // error
};

static const char *labels[DC_ScanClass_eCount] = {
    "<5 ms", "<20 ms", "<50 ms", "<150 ms", "<500 ms", ">500 ms", "Error",
};

static int rich;  // >= 256 colors

static int sq(int v) { return v * v; }

static short xterm256(unsigned rgb) {
    static const int lv[6] = { 0, 95, 135, 175, 215, 255 };
    int r = rgb >> 16 & 0xff, g = rgb >> 8 & 0xff, b = rgb & 0xff;
    int ci[3], comp[3] = { r, g, b };
    for (int k = 0; k < 3; k++) {
        int best = 0;
        for (int i = 1; i < 6; i++)
            if (sq(lv[i] - comp[k]) < sq(lv[best] - comp[k]))
                best = i;
        ci[k] = best;
    }
    int cube_d = sq(lv[ci[0]] - r) + sq(lv[ci[1]] - g) + sq(lv[ci[2]] - b);
    int gi = ((r + g + b) / 3 - 8) / 10;
    if (gi < 0) gi = 0;
    if (gi > 23) gi = 23;
    int gv = 8 + 10 * gi;
    int gray_d = sq(gv - r) + sq(gv - g) + sq(gv - b);
    if (gray_d < cube_d)
        return 232 + gi;
    return 16 + 36 * ci[0] + 6 * ci[1] + ci[2];
}

static short col(const Color *c) {
    return rich ? xterm256(c->rgb) : c->basic;
}

static void pair(short id, const Color *fg, const Color *bg) {
    init_pair(id, col(fg), col(bg));
}

void theme_init(void) {
    const char *cs = nl_langinfo(CODESET);
    theme_utf8 = cs && !strcmp(cs, "UTF-8");
    if (!has_colors())
        return;
    start_color();
    // shortcut: nearest xterm-256 instead of init_color() truecolor, which would clobber the user's palette
    rich = COLORS >= 256;

    pair(PAIR_TEXT, &c_text, &c_bg);
    pair(PAIR_PANEL, &c_text, &c_panel);
    pair(PAIR_BAR, &c_bg, &c_accent);
    pair(PAIR_ACCENT, &c_accent, &c_panel);
    pair(PAIR_SEL, &c_white, &c_sel);
    pair(PAIR_DIM, &c_dim, &c_panel);
    pair(PAIR_OK, &c_ok, &c_panel);
    pair(PAIR_WARN, &c_warn, &c_panel);
    pair(PAIR_ERR, &c_err, &c_panel);
    pair(PAIR_DANGER, &c_white, &c_danger);
    pair(PAIR_CELL_NONE, &c_dim, &c_none);
    for (int i = 0; i < DC_ScanClass_eCount; i++)
        pair(PAIR_CELL0 + i, &c_white, &c_cells[i]);
    bkgd(COLOR_PAIR(PAIR_TEXT));
}

const char *theme_cell_glyph(int c) {
    if (c == DC_ScanClass_eError)
        return theme_utf8 ? "\u2715" : "x";
    if (!rich) {
        // 8-color terminals cannot tell the grays apart: add texture.
        static const char *tex[] = { " ", ".", ":", " ", " ", " " };
        if (c >= 0 && c < DC_ScanClass_eError)
            return tex[c];
    }
    if (c == DC_ScanClass_eNone)
        return theme_utf8 ? "\u00b7" : ".";
    return " ";
}

int theme_cell_attr(int c) {
    if (c == DC_ScanClass_eNone || c < 0 || c >= DC_ScanClass_eCount)
        return COLOR_PAIR(PAIR_CELL_NONE);
    return COLOR_PAIR(PAIR_CELL0 + c) | (c == DC_ScanClass_eError ? A_BOLD : 0);
}

const char *theme_class_label(int c) {
    if (c < 0 || c >= DC_ScanClass_eCount)
        return "untested";
    return labels[c];
}
