#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "version.h"
#include "theme.h"
#include "widgets.h"

static void frame(WINDOW *w, int y, int x, int h, int wd, const char *title,
        int bg, int border, int tattr) {
    wattrset(w, bg);
    for (int i = 0; i < h; i++)
        mvwhline(w, y + i, x, ' ', wd);
    wattrset(w, border);
    mvwaddch(w, y, x, ACS_ULCORNER);
    mvwhline(w, y, x + 1, ACS_HLINE, wd - 2);
    mvwaddch(w, y, x + wd - 1, ACS_URCORNER);
    mvwvline(w, y + 1, x, ACS_VLINE, h - 2);
    mvwvline(w, y + 1, x + wd - 1, ACS_VLINE, h - 2);
    mvwaddch(w, y + h - 1, x, ACS_LLCORNER);
    mvwhline(w, y + h - 1, x + 1, ACS_HLINE, wd - 2);
    mvwaddch(w, y + h - 1, x + wd - 1, ACS_LRCORNER);
    if (title && wd > 8) {
        wattrset(w, tattr);
        mvwprintw(w, y, x + 2, " %.*s ", wd - 8, title);
    }
    wattrset(w, bg);
}

void ui_panel(WINDOW *w, int y, int x, int h, int wd, const char *title) {
    frame(w, y, x, h, wd, title, COLOR_PAIR(PAIR_PANEL), COLOR_PAIR(PAIR_DIM),
            COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
}

void ui_header(DC_Dev *dev, const char *what) {
    const char *sep = theme_utf8 ? "│" : "|";
    attrset(COLOR_PAIR(PAIR_BAR));
    mvhline(0, 0, ' ', COLS);
    attron(A_BOLD);
    mvprintw(0, 1, "vwhdd %s", WHDD_VERSION);
    attroff(A_BOLD);
    int right = what ? (int)strlen(what) + 2 : 0;
    if (dev) {
        char size[32], buf[512];
        ui_human_size(dev->capacity, size, sizeof(size));
        snprintf(buf, sizeof(buf), " %s %s  %s  S/N %s  %s  %s %s", sep, dev->dev_fs_name,
                dev->model_str ? dev->model_str : "?", dev->serial_no ? dev->serial_no : "?",
                size, ui_dev_kind(dev), dev->transport);
        int x = getcurx(stdscr);
        int room = COLS - x - right - 1;
        if (room > 0)
            addnstr(buf, room + (int)strlen(sep) - 1);  // addnstr counts bytes; sep may be 3-byte UTF-8
    }
    if (what && right < COLS - 20) {
        attron(A_BOLD);
        mvprintw(0, COLS - right, "%s", what);
        attroff(A_BOLD);
    }
}

void ui_keys(const char *keys) {
    char buf[256];
    attrset(COLOR_PAIR(PAIR_PANEL));
    mvhline(LINES - 1, 0, ' ', COLS);
    move(LINES - 1, 1);
    snprintf(buf, sizeof(buf), "%s", keys);
    for (char *tok = strtok(buf, "|"); tok; tok = strtok(NULL, "|")) {
        char *label = strchr(tok, ':');
        if (label)
            *label++ = '\0';
        if (getcurx(stdscr) + (int)strlen(tok) + 12 > COLS)
            break;
        attrset(COLOR_PAIR(PAIR_BAR) | A_BOLD);
        printw(" %s ", tok);
        attrset(COLOR_PAIR(PAIR_DIM));
        printw(" %s   ", label ? label : "");
    }
}

int ui_wrap(WINDOW *w, int y, int x, int h, int wd, const char *text, int attr) {
    int line = 0;
    const char *p = text;
    if (wd <= 0 || !text)
        return 0;
    if (h > 0)
        wattrset(w, attr);
    while (*p) {
        int len = strcspn(p, "\n");
        int take = len;
        if (take > wd) {
            take = wd;
            while (take > 0 && p[take] != ' ')
                take--;
            if (take == 0)
                take = wd;
        }
        if (h > 0 && line < h)
            mvwaddnstr(w, y + line, x, p, take);
        line++;
        p += take;
        if (take == len) {
            if (*p == '\n')
                p++;
        } else {
            while (*p == ' ')
                p++;
        }
    }
    return line;
}

int ui_too_small(void) {
    if (COLS >= UI_MIN_COLS && LINES >= UI_MIN_LINES)
        return 0;
    attrset(COLOR_PAIR(PAIR_TEXT));
    erase();
    mvprintw(LINES / 2, 0, "Terminal too small: need %dx%d", UI_MIN_COLS, UI_MIN_LINES);
    refresh();
    return 1;
}

static WINDOW *popup(int h, int w, int danger) {
    if (w > COLS - 2)
        w = COLS - 2;
    if (h > LINES - 2)
        h = LINES - 2;
    WINDOW *win = newwin(h, w, (LINES - h) / 2, (COLS - w) / 2);
    keypad(win, TRUE);
    wbkgd(win, COLOR_PAIR(danger ? PAIR_DANGER : PAIR_PANEL));
    return win;
}

static void popup_frame(WINDOW *win, const char *title, int danger) {
    int h = getmaxy(win), w = getmaxx(win);
    if (danger)
        frame(win, 0, 0, h, w, title, COLOR_PAIR(PAIR_DANGER), COLOR_PAIR(PAIR_DANGER) | A_BOLD,
                COLOR_PAIR(PAIR_DANGER) | A_BOLD);
    else
        frame(win, 0, 0, h, w, title, COLOR_PAIR(PAIR_PANEL), COLOR_PAIR(PAIR_ACCENT),
                COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
}

static void popup_close(WINDOW *win) {
    delwin(win);
    touchwin(stdscr);
    refresh();
}

static int is_enter(int ch) {
    return ch == '\n' || ch == '\r' || ch == KEY_ENTER;
}

int ui_menu(const char *title, const char **items, const char **helps, int n, int sel) {
    int w = strlen(title) + 8;
    for (int i = 0; i < n; i++)
        if ((int)strlen(items[i]) + 8 > w)
            w = strlen(items[i]) + 8;
    if (w < 56)
        w = 56;
    if (w > 78)
        w = 78;
    if (w > COLS - 4)
        w = COLS - 4;
    int helph = 0;
    for (int i = 0; helps && i < n; i++) {
        int hh = ui_wrap(NULL, 0, 0, 0, w - 4, helps[i], 0);
        if (hh > helph)
            helph = hh;
    }
    if (helph > 9)
        helph = 9;
    if (helph > LINES - n - 6)
        helph = LINES - n - 6;
    if (helph < 0)
        helph = 0;
    int h = n + 2 + (helph ? helph + 1 : 0);
    WINDOW *win = popup(h, w, 0);
    w = getmaxx(win);
    if (sel < 0 || sel >= n)
        sel = 0;
    int ret;
    for (;;) {
        popup_frame(win, title, 0);
        for (int i = 0; i < n; i++) {
            wattrset(win, i == sel ? COLOR_PAIR(PAIR_SEL) | A_BOLD : COLOR_PAIR(PAIR_PANEL));
            mvwhline(win, 1 + i, 1, ' ', w - 2);
            mvwprintw(win, 1 + i, 2, "%s %.*s", i == sel ? (theme_utf8 ? "▶" : ">") : " ", w - 6, items[i]);
        }
        if (helph) {
            wattrset(win, COLOR_PAIR(PAIR_ACCENT));
            mvwaddch(win, n + 1, 0, ACS_LTEE);
            mvwhline(win, n + 1, 1, ACS_HLINE, w - 2);
            mvwaddch(win, n + 1, w - 1, ACS_RTEE);
            ui_wrap(win, n + 2, 2, helph, w - 4, helps[sel], COLOR_PAIR(PAIR_DIM));
        }
        wrefresh(win);
        int ch = wgetch(win);
        if (ch == KEY_UP || ch == 'k')
            sel = (sel + n - 1) % n;
        else if (ch == KEY_DOWN || ch == 'j')
            sel = (sel + 1) % n;
        else if (ch == KEY_HOME)
            sel = 0;
        else if (ch == KEY_END)
            sel = n - 1;
        else if (is_enter(ch)) {
            ret = sel;
            break;
        } else if (ch == 27 || ch == 'q') {
            ret = -1;
            break;
        }
    }
    popup_close(win);
    return ret;
}

int ui_input(const char *title, const char *prompt, char *buf, size_t size, int danger) {
    int w = COLS - 4 < 68 ? COLS - 4 : 68;
    int ph = ui_wrap(NULL, 0, 0, 0, w - 4, prompt, 0);
    if (ph > LINES - 8)
        ph = LINES - 8;
    int h = ph + 5;
    int bg = COLOR_PAIR(danger ? PAIR_DANGER : PAIR_PANEL);
    WINDOW *win = popup(h, w, danger);
    size_t len = strlen(buf);
    int ret;
    curs_set(1);
    for (;;) {
        int fw = w - 4;
        popup_frame(win, title, danger);
        ui_wrap(win, 1, 2, ph, fw, prompt, bg | (danger ? A_BOLD : 0));
        size_t start = len >= (size_t)fw ? len - fw + 1 : 0;
        wattrset(win, COLOR_PAIR(PAIR_SEL));
        mvwhline(win, ph + 2, 2, ' ', fw);
        mvwaddnstr(win, ph + 2, 2, buf + start, fw - 1);
        wattrset(win, danger ? bg : (int)COLOR_PAIR(PAIR_DIM));
        mvwprintw(win, ph + 3, 2, "Enter: OK   Esc: cancel   Ctrl-U: clear");
        wmove(win, ph + 2, 2 + (int)(len - start));
        wrefresh(win);
        int ch = wgetch(win);
        if (is_enter(ch)) {
            ret = 0;
            break;
        } else if (ch == 27) {
            ret = -1;
            break;
        } else if ((ch == KEY_BACKSPACE || ch == 127 || ch == 8) && len) {
            buf[--len] = '\0';
        } else if (ch == 21) {
            buf[len = 0] = '\0';
        } else if (ch >= 32 && ch < 127 && len + 1 < size) {
            buf[len++] = ch;
            buf[len] = '\0';
        }
    }
    curs_set(0);
    popup_close(win);
    return ret;
}

void ui_message(const char *title, const char *text, int danger) {
    int w = COLS - 4 < 74 ? COLS - 4 : 74;
    int th = ui_wrap(NULL, 0, 0, 0, w - 4, text, 0);
    if (th > LINES - 8) {
        ui_pager(title, text, 0);
        return;
    }
    WINDOW *win = popup(th + 4, w, danger);
    popup_frame(win, title, danger);
    int bg = COLOR_PAIR(danger ? PAIR_DANGER : PAIR_PANEL);
    ui_wrap(win, 1, 2, th, w - 4, text, bg);
    wattrset(win, danger ? bg : (int)COLOR_PAIR(PAIR_DIM));
    mvwprintw(win, th + 2, (w - 17) / 2, "[ press any key ]");
    wrefresh(win);
    wgetch(win);
    popup_close(win);
}

void ui_banner(const char *text) {
    WINDOW *win = popup(5, strlen(text) + 8, 0);
    popup_frame(win, NULL, 0);
    wattrset(win, COLOR_PAIR(PAIR_ACCENT) | A_BOLD);
    mvwprintw(win, 2, 4, "%s", text);
    wrefresh(win);
    delwin(win);
}

static int smart_attr(const char *s) {
    static const int critical[] = { 5, 10, 171, 172, 181, 182, 184, 187, 188, 196, 197, 198, 199, 201 };
    static const int wear[] = { 177, 202, 231, 232, 233 };
    int id, val, worst, thr;
    char name[64], flags[16], fail[16], raw[32];
    const char *colon = strchr(s, ':');

    if (!strncmp(s, "===", 3))
        return COLOR_PAIR(PAIR_ACCENT) | A_BOLD;
    if (strstr(s, "FAILED") || strstr(s, "FAILING_NOW"))
        return COLOR_PAIR(PAIR_ERR) | A_BOLD;
    if (strstr(s, "PASSED"))
        return COLOR_PAIR(PAIR_OK) | A_BOLD;
    // smartctl -x (brief format) ATA row: ID NAME FLAGS VALUE WORST THRESH FAIL RAW
    if (sscanf(s, "%d %63s %15s %d %d %d %15s %31s", &id, name, flags, &val, &worst, &thr, fail, raw) == 8) {
        if (strcmp(fail, "-"))
            return COLOR_PAIR(PAIR_ERR) | A_BOLD;
        for (size_t i = 0; i < sizeof(critical) / sizeof(critical[0]); i++)
            if (id == critical[i] && strtoull(raw, NULL, 10) > 0)
                return COLOR_PAIR(PAIR_WARN) | A_BOLD;
        for (size_t i = 0; i < sizeof(wear) / sizeof(wear[0]); i++)
            if (id == wear[i] && val >= 1 && val <= 253) {
                if (val <= 10)
                    return COLOR_PAIR(PAIR_ERR) | A_BOLD;
                if (val <= 30)
                    return COLOR_PAIR(PAIR_WARN) | A_BOLD;
            }
        return COLOR_PAIR(PAIR_PANEL);
    }
    // NVMe health log
    if (colon && !strncmp(s, "Critical Warning", 16) && strtoul(colon + 1, NULL, 0))
        return COLOR_PAIR(PAIR_ERR) | A_BOLD;
    if (colon && !strncmp(s, "Media and Data Integrity Errors", 31) && strtoull(colon + 1, NULL, 10))
        return COLOR_PAIR(PAIR_WARN) | A_BOLD;
    if (colon && !strncmp(s, "Percentage Used:", 16)) {
        unsigned long used = strtoul(colon + 1, NULL, 10);
        if (used >= 90)
            return COLOR_PAIR(PAIR_ERR) | A_BOLD;
        if (used >= 70)
            return COLOR_PAIR(PAIR_WARN) | A_BOLD;
    }
    // fixed cut-offs: the threshold line is not tracked while scanning
    if (colon && !strncmp(s, "Available Spare:", 16)) {
        unsigned long spare = strtoul(colon + 1, NULL, 10);
        if (spare <= 10)
            return COLOR_PAIR(PAIR_ERR) | A_BOLD;
        if (spare <= 20)
            return COLOR_PAIR(PAIR_WARN) | A_BOLD;
    }
    if (!strncmp(s, "Error ", 6) && strstr(s, "occurred"))
        return COLOR_PAIR(PAIR_WARN);
    return COLOR_PAIR(PAIR_PANEL);
}

void ui_pager(const char *title, const char *text, int smart) {
    int n = 1;
    for (const char *p = text; *p; p++)
        n += *p == '\n';
    const char **line = calloc(n, sizeof(*line));
    int *len = calloc(n, sizeof(*len));
    if (!line || !len) {
        free(line);
        free(len);
        return;
    }
    n = 0;
    for (const char *p = text; *p || !n; ) {
        line[n] = p;
        len[n] = strcspn(p, "\n");
        p += len[n];
        n++;
        if (!*p)
            break;
        p++;
    }
    int top = 0, left = 0;
    for (;;) {
        int body = LINES - 2;
        if (ui_too_small())
            goto key;
        if (top > n - body)
            top = n - body;
        if (top < 0)
            top = 0;
        erase();
        ui_header(NULL, title);
        for (int i = 0; i < body; i++) {
            int k = top + i;
            int attr = COLOR_PAIR(PAIR_PANEL);
            char buf[512];
            if (k < n && smart) {
                snprintf(buf, sizeof(buf), "%.*s", len[k], line[k]);
                attr = smart_attr(buf);
            }
            attrset(attr);
            mvhline(1 + i, 0, ' ', COLS);
            if (k < n && left < len[k])
                mvaddnstr(1 + i, 1, line[k] + left, len[k] - left < COLS - 2 ? len[k] - left : COLS - 2);
        }
        ui_keys("Up/Dn PgUp/PgDn:scroll|Left/Right:pan|Home/End:jump|q:back");
        attrset(COLOR_PAIR(PAIR_DIM));
        mvprintw(LINES - 1, COLS - 16, "%6d/%-6d", top + body < n ? top + body : n, n);
        refresh();
key:;
        int ch = getch();
        switch (ch) {
            case KEY_UP: case 'k': top--; break;
            case KEY_DOWN: case 'j': top++; break;
            case KEY_PPAGE: top -= body; break;
            case KEY_NPAGE: case ' ': top += body; break;
            case KEY_HOME: case 'g': top = 0; left = 0; break;
            case KEY_END: case 'G': top = n; break;
            case KEY_LEFT: case 'h': left = left > 8 ? left - 8 : 0; break;
            case KEY_RIGHT: case 'l': left += 8; break;
            case 'q': case 27: case '\n': case '\r': case KEY_ENTER:
                free(line);
                free(len);
                return;
        }
    }
}

#define LOGQ 64
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static char *log_queue[LOGQ];
static int log_n, log_err;

void ui_log_push(enum DC_LogLevel level, char *msg) {
    pthread_mutex_lock(&log_mutex);
    if (log_n < LOGQ)
        log_queue[log_n++] = msg;
    else
        free(msg);
    if (level <= DC_LOG_ERROR)
        log_err = 1;
    pthread_mutex_unlock(&log_mutex);
}

void ui_log_flush(void) {
    char *q[LOGQ];
    pthread_mutex_lock(&log_mutex);
    int n = log_n, err = log_err;
    memcpy(q, log_queue, n * sizeof(q[0]));
    log_n = log_err = 0;
    pthread_mutex_unlock(&log_mutex);
    if (!n)
        return;
    size_t total = 1;
    for (int i = 0; i < n; i++)
        total += strlen(q[i]) + 2;
    char *text = malloc(total);
    if (text) {
        text[0] = '\0';
        for (int i = 0; i < n; i++) {
            strcat(text, q[i]);
            if (i + 1 < n)
                strcat(text, "\n\n");
        }
        ui_message(err ? "Error" : "Messages", text, err);
        free(text);
    }
    for (int i = 0; i < n; i++)
        free(q[i]);
}

void ui_human_size(uint64_t bytes, char *buf, size_t size) {
    static const char *unit[] = { "B", "KB", "MB", "GB", "TB", "PB" };
    double v = bytes;
    int u = 0;
    while (v >= 1000 && u < 5) {
        v /= 1000;
        u++;
    }
    snprintf(buf, size, u ? "%.2f %s" : "%.0f %s", v, unit[u]);
}

void ui_hms(double s, char *buf, size_t size) {
    if (s < 0) {
        snprintf(buf, size, "--:--:--");
        return;
    }
    unsigned long t = s;
    snprintf(buf, size, "%02lu:%02lu:%02lu", t / 3600, t / 60 % 60, t % 60);
}

const char *ui_dev_kind(DC_Dev *dev) {
    if (dev->rotational == 1)
        return "HDD";
    if (dev->rotational == 0)
        return strcmp(dev->transport, "nvme") ? "SSD" : "NVMe";
    return "?";
}
