#!/bin/sh
# AppRun for vwhdd.AppImage: GUI by default, ncurses TUI with --tui.
set -eu

APPDIR="$(dirname "$(readlink -f "$0")")"
export APPDIR

# linuxdeploy-plugin-qt writes its environment setup here; a custom AppRun must load it.
for hook in "${APPDIR}"/apprun-hooks/*.sh; do
    # shellcheck source=/dev/null
    [ -r "${hook}" ] && . "${hook}"
done

if [ "${1:-}" = "--tui" ]; then
    shift
    exec "${APPDIR}/usr/bin/vwhdd" "$@"
fi

exec "${APPDIR}/usr/sbin/vwhdd-gui" "$@"
