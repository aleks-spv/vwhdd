#include <ctype.h>
#include <curses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "utils.h"
#include "theme.h"
#include "widgets.h"
#include "selftest.h"

#define ST_FIELD 64
#define LINE_MAX_ 256
#define ROWS_MAX 32
#define REFRESH_S 5
#define STARTS(s, lit) (!strncmp((s), (lit), sizeof(lit) - 1))
#define ROW_FMT "%-3.3s %-16.16s %-24.24s %-9.9s %-7.7s %.*s"

// Column x of the log table (see ROW_FMT).
#define C_LBA 66

typedef struct {
    char num[ST_FIELD], type[ST_FIELD], status[ST_FIELD];
    char rem[ST_FIELD], hours[ST_FIELD], lba[ST_FIELD];
} ST_Row;

typedef struct {
    int running;
    int remaining;          // percent of current test left, -1 unknown
    char state[ST_FIELD];
    char cur_type[ST_FIELD];
    int poll[3];            // recommended polling minutes: short, extended, conveyance; -1 unknown
    int nrows;
    ST_Row rows[ROWS_MAX];
    char *raw;              // raw "smartctl -l selftest" text, shown when no row parsed
} ST_Info;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static const char *skip_ws(const char *s) {
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

// Copies the next line (without '\n') into buf; returns 0 at end of text.
static int next_line(const char **p, char *buf, size_t size) {
    if (!**p)
        return 0;
    size_t len = strcspn(*p, "\n");
    size_t take = len < size - 1 ? len : size - 1;
    memcpy(buf, *p, take);
    buf[take] = '\0';
    if (take && buf[take - 1] == '\r')
        buf[--take] = '\0';
    *p += len;
    if (**p == '\n')
        (*p)++;
    return 1;
}

static void copy_trim(char *dst, size_t size, const char *src) {
    snprintf(dst, size, "%s", skip_ws(src));
}

// Splits on runs of two spaces or tabs, the column gaps of smartctl tables.
static int split_cols(const char *s, char f[][ST_FIELD], int max) {
    int n = 0;
    while (*s && n < max) {
        const char *e = s;
        while (*e && !(e[0] == ' ' && e[1] == ' ') && *e != '\t')
            e++;
        size_t len = e - s < ST_FIELD - 1 ? (size_t)(e - s) : ST_FIELD - 1;
        memcpy(f[n], s, len);
        f[n][len] = '\0';
        n++;
        s = skip_ws(e);
    }
    return n;
}

static int type_index(const char *t) {
    if (STARTS(t, "Short"))
        return 0;
    if (STARTS(t, "Extended"))
        return 1;
    if (STARTS(t, "Conveyance"))
        return 2;
    return -1;
}

// Parses "smartctl -c": ATA and NVMe status and polling times.
static void parse_c(const char *txt, ST_Info *in) {
    char line[LINE_MAX_];
    const char *p = txt;
    int idx = -1;
    while (next_line(&p, line, sizeof(line))) {
        const char *t = skip_ws(line);
        if (strstr(t, "Self-test execution status:")) {
            int code = 0;
            const char *o = strchr(t, '(');
            if (o && sscanf(o, "(%d)", &code) == 1 && code >= 0xF0)
                in->running = 1;
            const char *s = o ? strchr(o, ')') : NULL;
            copy_trim(in->state, sizeof(in->state), s ? s + 1 : t);
        } else if (STARTS(t, "Self-test status:")) {
            const char *s = t + sizeof("Self-test status:") - 1;
            copy_trim(in->state, sizeof(in->state), s);
            if (strstr(s, "in progress") && !strstr(s, "No self-test")) {
                int done = 0;
                const char *o = strchr(s, '(');
                in->running = 1;
                if (o && sscanf(o, "(%d", &done) == 1)
                    in->remaining = 100 - done;
                // Type is the word before "self-test in progress"
                const char *e = strstr(s, "self-test in progress");
                if (e) {
                    const char *w = e;
                    while (w > s && w[-1] == ' ')
                        w--;
                    const char *b = w;
                    while (b > s && b[-1] != ' ')
                        b--;
                    size_t len = w - b < ST_FIELD - 1 ? (size_t)(w - b) : ST_FIELD - 1;
                    memcpy(in->cur_type, b, len);
                    in->cur_type[len] = '\0';
                }
            }
        } else if (strstr(t, "of test remaining")) {
            int rem = 0;
            if (sscanf(t, "%d", &rem) == 1) {
                in->remaining = rem;
                in->running = 1;
            }
        } else if (STARTS(t, "Short self-test routine")) {
            idx = 0;
        } else if (STARTS(t, "Extended self-test routine")) {
            idx = 1;
        } else if (STARTS(t, "Conveyance self-test routine")) {
            idx = 2;
        } else if (idx >= 0 && strstr(t, "recommended polling time")) {
            int v = 0;
            const char *o = strchr(t, '(');
            if (o && sscanf(o, "(%d", &v) == 1)
                in->poll[idx] = v;
            idx = -1;
        }
    }
}

// Parses "smartctl -l selftest": ATA "# N" rows and NVMe "N  Type ..." rows.
static void parse_log(const char *txt, ST_Info *in) {
    char line[LINE_MAX_], f[6][ST_FIELD];
    const char *p = txt;
    while (in->nrows < ROWS_MAX && next_line(&p, line, sizeof(line))) {
        const char *t = skip_ws(line);
        int ata = t[0] == '#';
        if (ata)
            t = skip_ws(t + 1);
        if (!isdigit((unsigned char)t[0]))
            continue;
        int n = split_cols(t, f, 6);
        if (n < 3)
            continue;
        ST_Row *r = &in->rows[in->nrows++];
        memset(r, 0, sizeof(*r));
        snprintf(r->num, sizeof(r->num), "%s", f[0]);
        snprintf(r->type, sizeof(r->type), "%s", f[1]);
        snprintf(r->status, sizeof(r->status), "%s", f[2]);
        if (ata) {
            if (n > 3)
                snprintf(r->rem, sizeof(r->rem), "%s", f[3]);
            if (n > 4)
                snprintf(r->hours, sizeof(r->hours), "%s", f[4]);
            if (n > 5)
                snprintf(r->lba, sizeof(r->lba), "%s", f[5]);
        } else {
            snprintf(r->rem, sizeof(r->rem), "-");
            if (n > 3)
                snprintf(r->hours, sizeof(r->hours), "%s", f[3]);
            if (n > 4)
                snprintf(r->lba, sizeof(r->lba), "%s", f[4]);
        }
    }
}

static char *smart(DC_Dev *dev, const char *args) {
    char *cmd, *out;
    if (asprintf(&cmd, "smartctl %s %s", args, dev->dev_path) == -1)
        return NULL;
    out = cmd_output(cmd);
    free(cmd);
    return out;
}

// Re-reads the device. Returns -1 and keeps the old data if smartctl printed nothing.
static int load(DC_Dev *dev, ST_Info *in) {
    char *c = smart(dev, "-c");
    char *l = smart(dev, "-l selftest");
    if (!(c && *c) && !(l && *l)) {
        free(c);
        free(l);
        return -1;
    }
    free(in->raw);
    memset(in, 0, sizeof(*in));
    in->remaining = -1;
    for (int k = 0; k < 3; k++)
        in->poll[k] = -1;
    parse_c(c ? c : "", in);
    parse_log(l ? l : "", in);
    if (in->running && !in->cur_type[0])
        for (int i = 0; i < in->nrows; i++)
            if (strstr(in->rows[i].status, "progress")) {
                snprintf(in->cur_type, sizeof(in->cur_type), "%s", in->rows[i].type);
                break;
            }
    if (!in->cur_type[0] && in->running)
        snprintf(in->cur_type, sizeof(in->cur_type), "?");
    in->raw = l ? strdup(l) : NULL;
    free(c);
    free(l);
    return 0;
}

// Shows the line of smartctl output that reports the result.
static void report(const char *title, const char *out) {
    char line[LINE_MAX_], hit[LINE_MAX_] = "", first[LINE_MAX_] = "";
    const char *p = out;
    if (!out || !*out) {
        ui_message(title, "smartctl not found (install smartmontools)", 1);
        return;
    }
    while (next_line(&p, line, sizeof(line))) {
        const char *t = skip_ws(line);
        if (!*t)
            continue;
        if (!first[0])
            snprintf(first, sizeof(first), "%s", t);
        if (strstr(t, "Testing has begun") || strstr(t, "aborted")) {
            snprintf(hit, sizeof(hit), "%s", t);
            break;
        }
    }
    if (hit[0])
        ui_message(title, hit, 0);
    else
        ui_message("Error", first[0] ? first : "smartctl: no output", 1);
}

static void run_cmd(DC_Dev *dev, const char *title, const char *args) {
    char *out = smart(dev, args);
    report(title, out);
    free(out);
}

static void fmt_min(int v, char *buf, size_t size) {
    if (v < 0)
        snprintf(buf, size, "n/a");
    else
        snprintf(buf, size, "%d min", v);
}

static int confirm_long(const ST_Info *in) {
    char help[160], est[16];
    fmt_min(in->poll[1], est, sizeof(est));
    snprintf(help, sizeof(help), "Estimated time: %s. The disk stays usable but slower while it runs.", est);
    const char *items[] = { "Yes, start extended test", "No" };
    const char *helps[] = { help, "Cancel" };
    return ui_menu("Extended self-test", items, helps, 2, 1) == 0;
}

static void row(int y, int x, const char *label, int attr, const char *val) {
    attrset(COLOR_PAIR(PAIR_DIM));
    mvprintw(y, x, "%-9s", label);
    attrset(attr);
    printw("%s", val);
}

static int row_attr(const ST_Row *r) {
    if (strstr(r->status, "progress"))
        return COLOR_PAIR(PAIR_WARN) | A_BOLD;
    if (strstr(r->status, "without error"))
        return COLOR_PAIR(PAIR_OK);
    if (!r->status[0])
        return COLOR_PAIR(PAIR_PANEL);
    return COLOR_PAIR(PAIR_ERR) | A_BOLD;
}

static void draw_status(const ST_Info *in) {
    char est[160], a[16], b[16], c[16];
    int bw = COLS - 21;
    int done = in->running && in->remaining >= 0 ? 100 - in->remaining : 0;
    if (done < 0)
        done = 0;
    if (done > 100)
        done = 100;

    ui_panel(stdscr, 1, 0, 6, COLS, "Status");
    row(2, 2, "State", in->running ? COLOR_PAIR(PAIR_OK) | A_BOLD : COLOR_PAIR(PAIR_PANEL),
            in->state[0] ? in->state : "unknown");
    row(3, 2, "Test", COLOR_PAIR(PAIR_PANEL), in->running ? in->cur_type : "none");

    attrset(COLOR_PAIR(PAIR_DIM));
    mvprintw(4, 2, "%-9s", "Progress");
    if (in->running && in->remaining >= 0) {
        int fill = done * bw / 100;
        attrset(COLOR_PAIR(PAIR_ACCENT));
        for (int i = 0; i < bw; i++)
            mvaddstr(4, 11 + i, i < fill ? (theme_utf8 ? "█" : "#") : (theme_utf8 ? "░" : "-"));
        attrset(COLOR_PAIR(PAIR_PANEL) | A_BOLD);
        printw(" %5.1f%%", (double)done);
    } else {
        row(4, 2, "Progress", COLOR_PAIR(PAIR_PANEL), "idle");
    }

    if (in->running) {
        int idx = type_index(in->cur_type);
        fmt_min(idx >= 0 ? in->poll[idx] : -1, a, sizeof(a));
        snprintf(est, sizeof(est), "%s (polling time for %s)", a, in->cur_type);
    } else {
        fmt_min(in->poll[0], a, sizeof(a));
        fmt_min(in->poll[1], b, sizeof(b));
        fmt_min(in->poll[2], c, sizeof(c));
        snprintf(est, sizeof(est), "Short %s | Extended %s | Conveyance %s", a, b, c);
    }
    row(5, 2, "Estimate", COLOR_PAIR(PAIR_PANEL), est);
}

static void draw_log(const ST_Info *in, int y, int h) {
    int lba_w = COLS - C_LBA - 2, avail = h - 3, yy = y + 2;
    ui_panel(stdscr, y, 0, h, COLS, "Self-test log");
    attrset(COLOR_PAIR(PAIR_DIM) | A_BOLD);
    mvprintw(y + 1, 2, ROW_FMT, "#", "Type", "Status", "Remaining", "Hours", lba_w, "LBA_of_first_error");

    if (in->nrows) {
        int shown = in->nrows < avail ? in->nrows : avail;
        for (int i = 0; i < shown; i++) {
            const ST_Row *r = &in->rows[i];
            attrset(row_attr(r));
            mvprintw(yy + i, 2, ROW_FMT, r->num, r->type, r->status, r->rem, r->hours, lba_w, r->lba);
        }
        return;
    }
    attrset(COLOR_PAIR(PAIR_DIM));
    if (!in->raw || !*in->raw) {
        mvaddstr(yy, 2, "No self-test log entries");
        return;
    }
    const char *p = in->raw;
    char line[LINE_MAX_];
    for (int i = 0; i < avail && next_line(&p, line, sizeof(line)); i++) {
        for (char *ch = line; *ch; ch++)
            if (*ch == '\t')
                *ch = ' ';
        mvprintw(yy + i, 2, "%.*s", COLS - 4, line);
    }
}

static void draw(DC_Dev *dev, const ST_Info *in) {
    erase();
    ui_header(dev, "SMART self-tests");
    draw_status(in);
    draw_log(in, 7, LINES - 8);
    ui_keys("s:Short|e:Extended|c:Conveyance|a:Abort|r:Refresh|q:Back");
    refresh();
}

static void reload(DC_Dev *dev, ST_Info *in, double *last) {
    load(dev, in);
    *last = now_s();
}

void selftest_screen(DC_Dev *dev) {
    ST_Info in;
    double last;
    memset(&in, 0, sizeof(in));
    if (load(dev, &in)) {
        ui_message("Self-test", "smartctl not found (install smartmontools)", 1);
        return;
    }
    last = now_s();
    timeout(100);
    for (;;) {
        if (in.running && now_s() - last >= REFRESH_S)
            reload(dev, &in, &last);
        if (!ui_too_small())
            draw(dev, &in);
        ui_log_flush();
        int ch = getch();
        if (ch == 'q' || ch == 27)
            break;
        switch (ch) {
            case 'r':
                reload(dev, &in, &last);
                break;
            case 's':
                run_cmd(dev, "Self-test", "-t short");
                reload(dev, &in, &last);
                break;
            case 'e':
                if (confirm_long(&in)) {
                    run_cmd(dev, "Self-test", "-t long");
                    reload(dev, &in, &last);
                }
                break;
            case 'c':
                run_cmd(dev, "Self-test", "-t conveyance");
                reload(dev, &in, &last);
                break;
            case 'a':
                run_cmd(dev, "Abort", "-X");
                reload(dev, &in, &last);
                break;
            case KEY_RESIZE:
                clear();
                break;
        }
    }
    timeout(-1);
    free(in.raw);
}
