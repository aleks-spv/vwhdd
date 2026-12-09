#ifndef TUI_THEME_H
#define TUI_THEME_H

#include "scan_stats.h"

// Color pairs. Cell pairs follow DC_ScanClass order.
enum {
    PAIR_TEXT = 1,
    PAIR_PANEL,
    PAIR_BAR,
    PAIR_ACCENT,
    PAIR_SEL,
    PAIR_DIM,
    PAIR_OK,
    PAIR_WARN,
    PAIR_ERR,
    PAIR_DANGER,     // popup background for destructive confirmations
    PAIR_CELL_NONE,
    PAIR_CELL0,      // + DC_ScanClass
};

extern int theme_utf8;

void theme_init(void);
// Glyph and attribute used to paint a map cell of class c (DC_ScanClass_eNone allowed).
const char *theme_cell_glyph(int c);
int theme_cell_attr(int c);
const char *theme_class_label(int c);

#endif // TUI_THEME_H
