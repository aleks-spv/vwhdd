#include <QApplication>
#include <QScreen>
#include <QTabWidget>
#include <QTimer>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "mainwindow.h"
#include "theme.h"

extern "C" {
#include "version.h"
}

static void usage() {
    printf("vwhdd-gui %s\n"
           "Usage: vwhdd-gui [--version] [--demo] [--tab NAME] [--screenshot FILE]\n"
           "  --demo             show synthetic scan data, no device access\n"
           "  --tab NAME         open the tab with this title (e.g. Passport)\n"
           "  --screenshot FILE  render the window offscreen (1280x800) to FILE and exit\n",
           WHDD_VERSION);
}

int main(int argc, char **argv) {
    bool demo = false;
    const char *shot = nullptr, *tab = nullptr;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--demo")) {
            demo = true;
        } else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) {
            shot = argv[++i];
        } else if (!strcmp(argv[i], "--tab") && i + 1 < argc) {
            tab = argv[++i];
        } else if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-V")) {
            printf("vwhdd-gui %s\n", WHDD_VERSION);
            return 0;
        } else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage();
            return 0;
        }
    }
    if (shot)
        setenv("QT_QPA_PLATFORM", "offscreen", 0);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("vwhdd-gui"));
    QApplication::setApplicationVersion(QStringLiteral(WHDD_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("vwhdd-gui"));
    Theme::apply(app);

    if (dc_init()) {
        fprintf(stderr, "vwhdd-gui: libdevcheck init failed\n");
        return 1;
    }

    MainWindow w(demo);
    if (tab) {
        auto *tabs = w.findChild<QTabWidget *>();
        for (int i = 0; tabs && i < tabs->count(); i++)
            if (tabs->tabText(i).compare(QString::fromLocal8Bit(tab), Qt::CaseInsensitive) == 0)
                tabs->setCurrentIndex(i);
    }
    if (shot) {
        w.resize(1280, 800);
        w.show();
        QTimer::singleShot(300, &w, [&w, shot] {
            bool ok = w.grab().save(QString::fromLocal8Bit(shot));
            fprintf(stderr, "screenshot %s: %s\n", shot, ok ? "saved" : "FAILED");
            QApplication::exit(ok ? 0 : 1);
        });
    } else {
        w.resize(1280, 820);
        w.show();
    }
    return app.exec();
}
