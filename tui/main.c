#include <ctype.h>
#include <curses.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "libdevcheck.h"
#include "utils.h"
#include "theme.h"
#include "widgets.h"
#include "scan_view.h"
#include "selftest.h"
#include "passport.h"
#include "ata_settings.h"
#include "erase.h"

static void log_cb(void *priv, enum DC_LogLevel level, const char *fmt, va_list vl) {
    (void)priv;
    if (level > DC_LOG_INFO)
        return;
    char *msg = dc_log_default_form_string(level, fmt, vl);
    if (msg)
        ui_log_push(level, msg);  // may run on the worker thread: shown later by ui_log_flush()
}

static int dev_has_hpa(DC_Dev *d) {
    return d->ata_capable && d->native_capacity && d->native_capacity != d->capacity;
}

static void draw_devices(DC_DevList *list, int sel) {
    int n = list ? dc_dev_list_size(list) : 0;
    char size[32], buf[256];
    erase();
    ui_header(NULL, geteuid() ? "not root: limited access" : "Select device");
    int th = LINES - 2 - 8;
    ui_panel(stdscr, 1, 0, th, COLS, "Devices");
    int mw = COLS - 70 > 16 ? COLS - 70 : 16;
    attrset(COLOR_PAIR(PAIR_DIM) | A_BOLD);
    mvprintw(2, 2, "%-8s %-*.*s %-20s %10s %-5s %-5s %s", "DEVICE", mw, mw, "MODEL", "SERIAL",
            "SIZE", "TYPE", "BUS", "FLAGS");
    for (int i = 0; i < n && i < th - 3; i++) {
        DC_Dev *d = dc_dev_list_get_entry(list, i);
        ui_human_size(d->capacity, size, sizeof(size));
        attrset(i == sel ? COLOR_PAIR(PAIR_SEL) | A_BOLD : COLOR_PAIR(PAIR_PANEL));
        mvhline(3 + i, 1, ' ', COLS - 2);
        mvprintw(3 + i, 2, "%-8s %-*.*s %-20.20s %10s %-5s %-5s ", d->dev_fs_name, mw, mw,
                d->model_str ? d->model_str : "?", d->serial_no ? d->serial_no : "", size,
                ui_dev_kind(d), d->transport);
        if (dev_has_hpa(d)) {
            attron(COLOR_PAIR(i == sel ? PAIR_SEL : PAIR_WARN) | A_BOLD);
            printw("HPA ");
        }
        if (d->mounted) {
            attron(COLOR_PAIR(i == sel ? PAIR_SEL : PAIR_WARN) | A_BOLD);
            printw("MOUNTED");
        }
    }
    if (!n) {
        attrset(COLOR_PAIR(PAIR_WARN) | A_BOLD);
        mvprintw(4, 2, geteuid() ? "No devices found. Run vwhdd as root." : "No devices found.");
    }

    // Details of the highlighted device
    int y = 1 + th;
    ui_panel(stdscr, y, 0, 8, COLS, "Details");
    if (n) {
        DC_Dev *d = dc_dev_list_get_entry(list, sel);
        attrset(COLOR_PAIR(PAIR_PANEL));
        mvprintw(y + 1, 2, "Path      %s", d->dev_path);
        mvprintw(y + 2, 2, "Model     %s", d->model_str ? d->model_str : "?");
        mvprintw(y + 3, 2, "Serial    %s", d->serial_no ? d->serial_no : "?");
        mvprintw(y + 4, 2, "Capacity  %s bytes, %s LBA", commaprint(d->capacity, size, sizeof(size)),
                commaprint(d->capacity / 512, buf, sizeof(buf)));
        mvprintw(y + 5, 2, "Kind      %s over %s%s", ui_dev_kind(d), d->transport,
                d->ata_capable ? ", ATA passthrough available" : "");
        if (dev_has_hpa(d)) {
            attrset(COLOR_PAIR(PAIR_WARN) | A_BOLD);
            mvprintw(y + 6, 2, "HPA       enabled, native capacity %s bytes",
                    commaprint(d->native_capacity, size, sizeof(size)));
        }
    }
    ui_keys("Enter:actions|p:passport|s:SMART|t:self-test|r:rescan|q:quit");
    refresh();
}

static void show_smart(DC_Dev *dev) {
    char title[64];
    ui_banner("Reading SMART...");
    char *text = dc_dev_smartctl_text(dev->dev_path, "-x");
    snprintf(title, sizeof(title), "SMART %s", dev->dev_fs_name);
    if (!text || !*text)
        ui_message("SMART", "smartctl produced no output. Is smartmontools installed?", 1);
    else
        ui_pager(title, text, 1);
    free(text);
}

static void show_passport(DC_Dev *dev) {
    char *pp = dc_dev_passport(dev), *text = NULL, title[64];
    size_t size = 0;
    FILE *f = open_memstream(&text, &size);
    if (f) {
        for (char *line = strtok(pp, "\n"); line; line = strtok(NULL, "\n")) {
            char *tab = strchr(line, '\t');
            if (line[0] == '#')
                fprintf(f, "\n=== %s ===\n", line + 1);
            else if (tab)
                fprintf(f, "%-18.*s %s\n", (int)(tab - line), line, tab + 1);
        }
        fclose(f);
        snprintf(title, sizeof(title), "Passport %s", dev->dev_fs_name);
        ui_pager(title, text, 1);
    }
    free(text);
    free(pp);
}

static int confirm_invasive(DC_Dev *dev, DC_Procedure *proc) {
    char prompt[512], typed[64] = "";
    snprintf(prompt, sizeof(prompt),
            "%s WRITES to %s (%s, S/N %s). Data on it may be destroyed.%s\n\n"
            "Type the device name \"%s\" to confirm:",
            proc->display_name, dev->dev_path, dev->model_str ? dev->model_str : "?",
            dev->serial_no ? dev->serial_no : "?",
            dev->mounted ? "\n\nTHE DEVICE IS MOUNTED! Unmount it first." : "",
            dev->dev_fs_name);
    if (ui_input("Destructive operation", prompt, typed, sizeof(typed), 1))
        return 0;
    return !strcmp(typed, dev->dev_fs_name);
}

static int ask_option(DC_Procedure *proc, DC_ProcedureOption *opt, DC_OptionSetting *set) {
    char title[128];
    snprintf(title, sizeof(title), "%s: %s", proc->display_name, opt->name);
    if (opt->choices) {
        int n = 0, sel = 0;
        while (opt->choices[n])
            n++;
        const char *helps[n];
        for (int i = 0; i < n; i++) {
            helps[i] = opt->help;
            if (set->value && !strcmp(set->value, opt->choices[i]))
                sel = i;
        }
        sel = ui_menu(title, (const char **)opt->choices, helps, n, sel);
        if (sel < 0)
            return 1;
        free(set->value);
        set->value = strdup(opt->choices[sel]);
        return 0;
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", set->value ? set->value : "");
    for (;;) {
        if (ui_input(title, opt->help, buf, sizeof(buf), 0))
            return 1;
        char *end;
        if (opt->type != DC_ProcedureOptionType_eInt64 || (buf[0] && (strtoll(buf, &end, 10), !*end)))
            break;
        ui_message("Invalid value", "Enter a decimal number.", 1);
    }
    free(set->value);
    set->value = strdup(buf);
    return 0;
}

// action != NULL: preset value of the "action" option (Read test bad block mode), not asked again
static void run_procedure(DC_Dev *dev, DC_Procedure *proc, const char *action) {
    DC_OptionSetting *set = calloc(proc->options_num + 1, sizeof(*set));
    DC_ProcedureCtx *ctx;
    int r = 0, i;
    if (!set)
        return;
    if ((proc->flags & DC_PROC_FLAG_INVASIVE) && !confirm_invasive(dev, proc))
        goto out;
    for (i = 0; i < proc->options_num; i++) {
        set[i].name = proc->options[i].name;
        if (proc->suggest_default_value(dev, &set[i])) {
            ui_message("Error", "No default value for option", 1);
            goto out;
        }
        if (action && !strcmp(set[i].name, "action")) {
            free(set[i].value);
            set[i].value = strdup(action);
            continue;
        }
        if ((r = ask_option(proc, &proc->options[i], &set[i])))
            goto out;
    }
    for (i = 0; i < proc->options_num; i++)
        if (!strcmp(set[i].name, "use_journal") && !strcmp(set[i].value, "yes"))
            ui_banner("Processing copy journal, please wait...");

    if (dc_procedure_open(proc, dev, &ctx, set)) {
        ui_log_flush();
        ui_message("Error", "Procedure failed to start.", 1);
        goto out;
    }
    if (proc->perform) {
        char title[96];
        if (action)
            snprintf(title, sizeof(title), "Read test + %c%s", toupper((unsigned char)action[0]), action + 1);
        else
            snprintf(title, sizeof(title), "%s", proc->display_name);
        scan_view_run(ctx, title);
    }
    dc_procedure_close(ctx);
    ui_log_flush();
out:
    for (i = 0; i < proc->options_num; i++)
        free(set[i].value);
    free(set);
}

static void show_result(const char *title, int ret, char *out) {
    ui_message(ret ? "Failed" : title, out && *out ? out : "(no output)", ret);
    free(out);
}

static void drive_settings(DC_Dev *dev) {
    static const char *items[] = { "APM level", "AAM level", "Write cache", "Read look-ahead" };
    static const char *helps[] = {
        "Advanced Power Management: 1-127 allow spin-down, 128-254 no spin-down (254 = max performance), 255 = disable.",
        "Automatic Acoustic Management: 128 = quietest seeks, 254 = fastest. Obsolete on most modern drives.",
        "Volatile write cache. Off is safer on power loss but much slower.",
        "Read look-ahead (prefetch).",
    };
    static const char *onoff[] = { "on", "off" };
    const char *onoff_help[] = { helps[2], helps[2] };
    int what = ui_menu("Drive settings", items, helps, 4, 0), value;
    if (what < 0)
        return;
    if (what >= DC_AtaSetting_eWriteCache) {
        onoff_help[0] = onoff_help[1] = helps[what];
        int sel = ui_menu(items[what], onoff, onoff_help, 2, 0);
        if (sel < 0)
            return;
        value = !sel;
    } else {
        char buf[16], *end;
        snprintf(buf, sizeof(buf), "254");
        if (ui_input(items[what], helps[what], buf, sizeof(buf), 0))
            return;
        value = (int)strtol(buf, &end, 10);
        if (!buf[0] || *end) {
            ui_message("Invalid value", "Enter a decimal number.", 1);
            return;
        }
    }
    char *out;
    ui_banner("Running hdparm...");
    int ret = dc_dev_ata_setting(dev, what, value, &out);
    show_result(items[what], ret, out);
}

static void secure_erase(DC_Dev *dev) {
    const DC_EraseMethod *methods;
    int n = dc_dev_erase_methods(dev, &methods);
    const char *items[8], *helps[8];
    for (int i = 0; i < n && i < 8; i++) {
        items[i] = methods[i].name;
        helps[i] = methods[i].help;
    }
    int sel = ui_menu("Secure Erase / Sanitize", items, helps, n, 0);
    if (sel < 0)
        return;
    const DC_EraseMethod *m = &methods[sel];
    ui_banner("Checking the drive...");
    const char *blocker = dc_dev_erase_blocker(dev, m);
    if (blocker) {
        ui_message("Not available", blocker, 1);
        return;
    }
    char prompt[1024], typed[64] = "", est[32] = "unknown";
    int min = dc_dev_erase_minutes(dev, m);
    if (min)
        snprintf(est, sizeof(est), "%d min", min);
    snprintf(prompt, sizeof(prompt),
            "%s: ALL DATA on %s (%s, S/N %s) will be PERMANENTLY destroyed by the drive firmware.%s "
            "This cannot be stopped once started. Estimated time: %s. Do not power off the PC.\n\n"
            "Type ERASE %s to confirm:",
            m->name, dev->dev_path, dev->model_str ? dev->model_str : "?", dev->serial_no ? dev->serial_no : "?",
            strstr(m->id, "sanitize") && !strcmp(dev->transport, "nvme")
                    ? " Sanitize also erases EVERY OTHER NAMESPACE of this controller." : "",
            est, dev->dev_fs_name);
    if (ui_input(m->name, prompt, typed, sizeof(typed), 1))
        return;
    char expect[64];
    snprintf(expect, sizeof(expect), "ERASE %s", dev->dev_fs_name);
    if (strcmp(typed, expect)) {
        ui_message("Cancelled", "Confirmation text did not match. Nothing was done.", 0);
        return;
    }
    char banner[160], *out;
    snprintf(banner, sizeof(banner), "%s in progress (est. %s). Do not power off.", m->name, est);
    ui_banner(banner);
    int ret = dc_dev_erase(dev, m, &out);
    show_result("Erase completed", ret, out);
}

// Victoria-style bad block mode: Ignore = plain read_test, others = read_remap with preset action
static void read_test_menu(DC_Dev *dev, DC_Procedure *read_test) {
    static const char *items[] = { "Ignore", "Remap", "Erase", "Refresh" };
    static const char *actions[] = { NULL, "remap", "erase", "refresh" };
    static const char *helps[] = {
        "Read only. Nothing is written to the disk; bad blocks are just shown on the map and in the list.",
        "Unreadable sectors are overwritten with zeros so the drive replaces them with spare sectors. "
        "Their content is lost (it was unreadable anyway); all readable data stays untouched.",
        "When a block fails, the whole 128 KiB block is zero-filled, including its readable sectors. "
        "Use when Remap cannot fix a block.",
        "Every block is read and written back with its own data, which restores weak sectors. "
        "Data is kept, but it is slow and must not be interrupted by a power loss.",
    };
    int sel = ui_menu("Read test: bad blocks", items, helps, 4, 0);
    if (sel < 0)
        return;
    DC_Procedure *proc = sel ? dc_find_procedure("read_remap") : read_test;
    if (proc)
        run_procedure(dev, proc, actions[sel]);
}

static void actions_menu(DC_Dev *dev) {
    const char *items[32], *helps[32];
    DC_Procedure *procs[32];
    int n = 0;
    items[n] = "Passport";
    helps[n] = "Drive identity and capabilities from ATA IDENTIFY (or smartctl -i): firmware, LBAs, sector size, rpm, SATA speed, SMART/AAM/APM/HPA/DCO/TRIM, security state.";
    procs[n++] = NULL;
    items[n] = "SMART report";
    helps[n] = "Full smartctl -x report: health, attributes, error and self-test logs. Critical attributes are highlighted.";
    procs[n++] = NULL;
    items[n] = "SMART self-tests";
    helps[n] = "Run, watch and abort drive self-tests (short / extended / conveyance) and view the self-test log.";
    procs[n++] = NULL;
    const DC_EraseMethod *em;
    int ata = dev->ata_capable, erase = dc_dev_erase_methods(dev, &em) > 0;
    if (ata) {
        items[n] = "Drive settings";
        helps[n] = "APM / AAM levels, write cache and read look-ahead (via hdparm).";
        procs[n++] = NULL;
    }
    if (erase) {
        items[n] = "Secure Erase / Sanitize";
        helps[n] = "Firmware wipes the whole drive: ATA Secure Erase, NVMe Format/Sanitize or SCSI Sanitize. "
                "DESTROYS ALL DATA.";
        procs[n++] = NULL;
    }
    for (DC_Procedure *p = NULL; (p = dc_get_next_procedure(p)) && n < 32; ) {
        if (!strcmp(p->name, "smart_show") || !strcmp(p->name, "read_remap"))
            continue;  // SMART pager replaces smart_show; read_remap = Read test bad block mode
        if (!dev->ata_capable && (p->flags & DC_PROC_FLAG_REQUIRES_ATA))
            continue;
        items[n] = p->display_name;
        helps[n] = p->help ? p->help : "";
        procs[n++] = p;
    }
    char title[64];
    snprintf(title, sizeof(title), "Actions: %s", dev->dev_fs_name);
    int sel = ui_menu(title, items, helps, n, 0);
    if (sel < 0)
        return;
    if (sel == 0)
        show_passport(dev);
    else if (sel == 1)
        show_smart(dev);
    else if (sel == 2)
        selftest_screen(dev);
    else if (ata && sel == 3)
        drive_settings(dev);
    else if (erase && sel == 3 + ata)
        secure_erase(dev);
    else if (!strcmp(procs[sel]->name, "read_test"))
        read_test_menu(dev, procs[sel]);
    else
        run_procedure(dev, procs[sel], NULL);
}

int main(int argc, char **argv) {
    if (argc > 1 && (!strcmp(argv[1], "--version") || !strcmp(argv[1], "-V"))) {
        printf("vwhdd %s\n", WHDD_VERSION);
        return 0;
    }
    if (argc > 1) {
        printf("vwhdd %s - disk drive diagnostics (terminal UI)\n"
               "Usage: vwhdd [--version]\n", WHDD_VERSION);
        return strcmp(argv[1], "--help") && strcmp(argv[1], "-h") ? 1 : 0;
    }
    setlocale(LC_ALL, "");
    if (dc_init()) {
        fprintf(stderr, "libdevcheck init failed\n");
        return 1;
    }
    dc_log_set_callback(log_cb, NULL);
    DC_DevList *list = dc_dev_list();

    // Draw box lines as Unicode in UTF-8 locales instead of VT100 alternate charset.
    setenv("NCURSES_NO_UTF8_ACS", "1", 0);
    initscr();
    theme_init();
    noecho();
    cbreak();
    keypad(stdscr, TRUE);
    curs_set(0);
    set_escdelay(25);

    int sel = 0;
    for (;;) {
        int n = list ? dc_dev_list_size(list) : 0;
        if (sel >= n)
            sel = n ? n - 1 : 0;
        if (!ui_too_small())
            draw_devices(list, sel);
        ui_log_flush();
        int ch = getch();
        if (ch == 'q' || ch == 27)
            break;
        if (ch == KEY_UP || ch == 'k')
            sel = sel > 0 ? sel - 1 : sel;
        else if (ch == KEY_DOWN || ch == 'j')
            sel = sel + 1 < n ? sel + 1 : sel;
        else if (ch == 'r' || ((ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == 's' || ch == 'p' || ch == 't') && n)) {
            DC_Dev *dev = dc_dev_list_get_entry(list, sel);
            if (ch == 's')
                show_smart(dev);
            else if (ch == 'p')
                show_passport(dev);
            else if (ch == 't')
                selftest_screen(dev);
            else if (ch != 'r')
                actions_menu(dev);
            // capacity/HPA/mount state may have changed
            if (list)
                dc_dev_list_free(list);
            list = dc_dev_list();
        }
    }
    endwin();
    if (list)
        dc_dev_list_free(list);
    return 0;
}
