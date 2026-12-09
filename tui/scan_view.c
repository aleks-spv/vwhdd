#include <curses.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "scan_stats.h"
#include "utils.h"
#include "theme.h"
#include "widgets.h"
#include "scan_view.h"

#define MAP_CELLS 16384
#define RIGHT_W 34
#define SPEED_H 5

static int on_block(DC_ProcedureCtx *ctx, void *priv) {
    dc_scan_stats_add(priv, &ctx->report);
    return 0;
}

// Stats cells covered by display cell d of n.
static void span(const DC_ScanStats *s, uint64_t d, uint64_t n, uint32_t *a, uint32_t *b) {
    *a = d * s->nb_cells / n;
    *b = (d + 1) * s->nb_cells / n;
    if (*b <= *a)
        *b = *a + 1;
}

static void draw_map(const DC_ScanStats *s, int y, int x, int h, int w, int running) {
    uint64_t n = (uint64_t)h * w;
    uint64_t cur = (unsigned __int128)(s->cur_lba - s->start_lba) * n / (s->end_lba - s->start_lba);
    for (uint64_t d = 0; d < n; d++) {
        uint32_t a, b;
        span(s, d, n, &a, &b);
        int worst = -1;
        for (uint32_t c = a; c < b; c++)
            if (s->cell_class[c] != DC_ScanClass_eNone && s->cell_class[c] > worst)
                worst = s->cell_class[c];
        if (worst < 0)
            worst = DC_ScanClass_eNone;
        attrset(theme_cell_attr(worst) | (running && d == cur ? A_REVERSE : 0));
        mvaddstr(y + d / w, x + d % w, theme_cell_glyph(worst));
    }
}

static void draw_speed(const DC_ScanStats *s, int y, int x, int h, int w, double *max_mbs) {
    static const char *bars[] = { " ", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };
    double v[w], max = 0;
    for (int col = 0; col < w; col++) {
        uint32_t a, b;
        uint64_t sum = 0, cnt = 0;
        span(s, col, w, &a, &b);
        for (uint32_t c = a; c < b; c++)
            if (s->cell_speed_kbs[c]) {
                sum += s->cell_speed_kbs[c];
                cnt++;
            }
        v[col] = cnt ? (double)sum / cnt : 0;
        if (v[col] > max)
            max = v[col];
    }
    *max_mbs = max * 1024 / 1e6;
    attrset(COLOR_PAIR(PAIR_ACCENT));
    for (int col = 0; col < w; col++) {
        int level = max > 0 ? (int)(v[col] / max * h * 8 + 0.5) : 0;
        for (int r = 0; r < h; r++) {
            int fill = level - r * 8;
            fill = fill < 0 ? 0 : fill > 8 ? 8 : fill;
            const char *g = theme_utf8 ? bars[fill] : fill >= 4 ? "#" : fill ? "." : " ";
            mvaddstr(y + h - 1 - r, x + col, g);
        }
    }
}

static void row(int y, int x, const char *label, int attr, const char *fmt, const char *val) {
    attrset(COLOR_PAIR(PAIR_DIM));
    mvprintw(y, x, "%-8s", label);
    attrset(attr);
    printw(fmt, val);
}

static void draw(DC_ProcedureCtx *ctx, DC_ScanStats *s, const char *title, int done, int stopping) {
    char a[64], b[64], buf[192];
    int rx = COLS - RIGHT_W, mw = rx, mh = LINES - 2 - SPEED_H;
    int iw = RIGHT_W - 4;

    erase();
    ui_header(ctx->dev, title);
    dc_scan_stats_lock(s);

    // Surface map
    uint64_t cell_bytes = (s->end_lba - s->start_lba) * 512 / ((uint64_t)(mh - 2) * (mw - 2));
    ui_human_size(cell_bytes, a, sizeof(a));
    snprintf(buf, sizeof(buf), "Surface map %s 1 cell = %s", theme_utf8 ? "·" : "-", a);
    ui_panel(stdscr, 1, 0, mh, mw, buf);
    draw_map(s, 2, 1, mh - 2, mw - 2, !done);

    // Speed profile across the disk
    double max_mbs;
    ui_panel(stdscr, 1 + mh, 0, SPEED_H, mw, NULL);
    draw_speed(s, 2 + mh, 1, SPEED_H - 2, mw - 2, &max_mbs);
    snprintf(buf, sizeof(buf), " Speed profile %s peak %.1f MB/s ", theme_utf8 ? "·" : "-", max_mbs);
    attrset(COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    mvaddnstr(1 + mh, 2, buf, mw - 4);

    // Status
    int y = 1;
    ui_panel(stdscr, y, rx, 9, RIGHT_W, "Status");
    const char *state;
    int sattr;
    if (!done && !stopping) {
        state = theme_utf8 ? "● RUNNING" : "* RUNNING";
        sattr = COLOR_PAIR(PAIR_OK) | A_BOLD;
    } else if (!done) {
        state = "STOPPING...";
        sattr = COLOR_PAIR(PAIR_WARN) | A_BOLD;
    } else if (stopping) {
        state = theme_utf8 ? "■ STOPPED" : "# STOPPED";
        sattr = COLOR_PAIR(PAIR_WARN) | A_BOLD;
    } else {
        state = theme_utf8 ? "✔ DONE" : "+ DONE";
        sattr = COLOR_PAIR(PAIR_OK) | A_BOLD;
    }
    row(y + 1, rx + 2, "State", sattr, "%s", state);

    double frac = ctx->progress.den ? (double)ctx->progress.num / ctx->progress.den : 0;
    int bw = iw - 7, fill = frac * bw;
    attrset(COLOR_PAIR(PAIR_ACCENT));
    for (int i = 0; i < bw; i++)
        mvaddstr(y + 2, rx + 2 + i, i < fill ? (theme_utf8 ? "█" : "#") : (theme_utf8 ? "░" : "-"));
    attrset(COLOR_PAIR(PAIR_PANEL) | A_BOLD);
    printw(" %5.1f%%", frac * 100);

    row(y + 3, rx + 2, "LBA", COLOR_PAIR(PAIR_PANEL), "%s", commaprint(s->cur_lba, a, sizeof(a)));
    snprintf(b, sizeof(b), "%.1f MB/s", s->cur_speed_kbs * 1024 / 1e6);
    row(y + 4, rx + 2, "Speed", COLOR_PAIR(PAIR_PANEL) | A_BOLD, "%s", b);
    snprintf(b, sizeof(b), "%.1f ms", s->max_access_us / 1000.0);
    row(y + 5, rx + 2, "Max lat", COLOR_PAIR(PAIR_PANEL), "%s", b);
    ui_hms(dc_scan_stats_elapsed_s(s), a, sizeof(a));
    ui_hms(stopping ? -1 : done ? 0 : dc_scan_stats_eta_s(s), b, sizeof(b));
    snprintf(buf, sizeof(buf), "%s  ETA %s", a, b);
    row(y + 6, rx + 2, "Time", COLOR_PAIR(PAIR_PANEL), "%s", buf);
    snprintf(buf, sizeof(buf), "%" PRIu64, s->nb_errors);
    row(y + 7, rx + 2, "Errors", COLOR_PAIR(s->nb_errors ? PAIR_ERR : PAIR_OK) | A_BOLD, "%-6s", buf);
    if (s->nb_remapped) {
        attrset(COLOR_PAIR(PAIR_DIM));
        printw("Remap ");
        attrset(COLOR_PAIR(PAIR_OK) | A_BOLD);
        printw("%" PRIu64, s->nb_remapped);
    }

    // Legend with counters
    y += 9;
    ui_panel(stdscr, y, rx, DC_ScanClass_eCount + 2, RIGHT_W, "Blocks");
    for (int c = 0; c < DC_ScanClass_eCount; c++) {
        attrset(theme_cell_attr(c));
        mvaddstr(y + 1 + c, rx + 2, theme_cell_glyph(c));
        addstr(c == DC_ScanClass_eError ? " " : theme_cell_glyph(c));
        attrset(COLOR_PAIR(PAIR_PANEL));
        printw(" %-8s", theme_class_label(c));
        const char *cnt = commaprint(s->counts[c], a, sizeof(a));
        attrset(COLOR_PAIR(c >= DC_ScanClass_eSlow && s->counts[c] ? PAIR_ERR :
                    c == DC_ScanClass_e500ms && s->counts[c] ? PAIR_WARN : PAIR_PANEL) | A_BOLD);
        mvprintw(y + 1 + c, rx + RIGHT_W - 2 - (int)strlen(cnt), "%s", cnt);
    }

    // Error log, newest first
    y += DC_ScanClass_eCount + 2;
    int eh = LINES - 1 - y;
    if (eh >= 3) {
        ui_panel(stdscr, y, rx, eh, RIGHT_W, "Bad blocks");
        if (!s->nb_errors) {
            attrset(COLOR_PAIR(PAIR_OK));
            mvaddstr(y + 1, rx + 2, "none");
        }
        for (int i = 0; i < eh - 2; i++) {
            const DC_ScanError *e = dc_scan_stats_error(s, i);
            if (!e)
                break;
            attrset(COLOR_PAIR(e->status == DC_BlockStatus_eRemapped ? PAIR_OK : PAIR_ERR));
            mvprintw(y + 1 + i, rx + 2, "%-19s %s", commaprint(e->lba, a, sizeof(a)),
                    dc_block_status_name(e->status));
        }
    }
    dc_scan_stats_unlock(s);

    ui_keys(done ? "Enter/q:back" : "q/Esc:stop");
    refresh();
}

int scan_view_run(DC_ProcedureCtx *ctx, const char *title) {
    DC_ScanStats st;
    pthread_t tid;
    if (dc_scan_stats_init(&st, 0, ctx->dev->capacity / 512, MAP_CELLS)) {
        ui_message("Error", "Device reports zero capacity", 1);
        return 1;
    }
    if (dc_procedure_perform_loop_detached(ctx, on_block, &st, &tid)) {
        dc_scan_stats_free(&st);
        ui_message("Error", "Failed to start worker thread", 1);
        return 1;
    }
    int done = 0, stopping = 0;
    timeout(100);
    for (;;) {
        if (!done && ctx->finished) {
            pthread_join(tid, NULL);
            done = 1;
        }
        if (!ui_too_small())
            draw(ctx, &st, title, done, stopping);
        int ch = getch();
        if (ch == 'q' || ch == 27 || (done && (ch == '\n' || ch == '\r' || ch == KEY_ENTER))) {
            if (done)
                break;
            ctx->interrupt = 1;
            stopping = 1;
        }
    }
    timeout(-1);
    dc_scan_stats_free(&st);
    return 0;
}
