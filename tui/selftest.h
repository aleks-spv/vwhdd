#ifndef TUI_SELFTEST_H
#define TUI_SELFTEST_H

#include "libdevcheck.h"

// Full-screen SMART self-test status and log; start/abort controls. Returns on q.
void selftest_screen(DC_Dev *dev);

#endif // TUI_SELFTEST_H
