#ifndef TUI_SCAN_VIEW_H
#define TUI_SCAN_VIEW_H

#include "procedure.h"

// Runs the opened procedure in a worker thread and shows the Victoria-style
// surface map until it finishes or the user stops it. Caller closes ctx.
int scan_view_run(DC_ProcedureCtx *ctx, const char *title);

#endif // TUI_SCAN_VIEW_H
