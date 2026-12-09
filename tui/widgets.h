#ifndef TUI_WIDGETS_H
#define TUI_WIDGETS_H

#include <curses.h>
#include <stddef.h>
#include <inttypes.h>
#include "device.h"
#include "log.h"

#define UI_MIN_COLS 80
#define UI_MIN_LINES 24

// Drawing on stdscr / any window.
void ui_panel(WINDOW *w, int y, int x, int h, int wd, const char *title);
void ui_header(DC_Dev *dev, const char *what);
// keys: "Enter:open|s:SMART|q:quit"
void ui_keys(const char *keys);
// Word-wraps text into the box; returns lines it needs (draws nothing if h <= 0).
int ui_wrap(WINDOW *w, int y, int x, int h, int wd, const char *text, int attr);
int ui_too_small(void);

// Modal popups. Return -1 on cancel.
int ui_menu(const char *title, const char **items, const char **helps, int n, int sel);
int ui_input(const char *title, const char *prompt, char *buf, size_t size, int danger);
void ui_message(const char *title, const char *text, int danger);
// Non-blocking banner; caller redraws over it.
void ui_banner(const char *text);
// Full-screen scrollable text. smart != 0 highlights smartctl output.
void ui_pager(const char *title, const char *text, int smart);

// Thread-safe log queue fed by libdevcheck's log callback.
void ui_log_push(enum DC_LogLevel level, char *msg);
void ui_log_flush(void);

void ui_human_size(uint64_t bytes, char *buf, size_t size);
void ui_hms(double s, char *buf, size_t size);
const char *ui_dev_kind(DC_Dev *dev);

#endif // TUI_WIDGETS_H
