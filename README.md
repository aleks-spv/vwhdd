# vwhdd

Victoria-style disk diagnostics for Linux: HDD, SSD, NVMe, SAS.

Fork of whdd (https://github.com/whdd/whdd), GPLv3.

## Features

- Surface read test with latency map: <5 / <20 / <50 / <150 / <500 / >500 ms, plus errors
- Victoria-style Remap ("Read test + Remap bad sectors"): unreadable physical sectors are
  rewritten with zeros so the drive reallocates them, then verified; "erase" mode zero-fills
  the whole failed 128 KiB block. Readable data is not touched in "remap" mode.
- Scan order forward / backward / butterfly, start and end LBA
- Refresh mode: read every block and write the same data back (weak/slow sectors)
- Passport: model, firmware, LBAs, sector size, rpm, SATA speed, feature and security state
- SMART report (`smartctl -x`) with critical attributes highlighted
- SMART self-tests: short / extended / conveyance, progress, abort, self-test log
- Drive settings (via `hdparm`): APM, AAM, write cache, read look-ahead
- ATA Secure Erase (normal / enhanced) with freeze/lock checks and automatic password cleanup
- Save report (passport + scan result + log) from the GUI
- HPA show and set
- Zero-fill
- Device copy with bad-block strategies
- Two UIs:
  - `vwhdd`: ncurses TUI
  - `vwhdd-gui`: Qt6 GUI

## Build packages

```sh
./build-packages.sh [deb|rpm|appimage|all]   # default: all
```

Needs Docker (with buildx). Output goes to `dist/`. Base images can be overridden with
`DEB_BASE_IMAGE` (default `linuxdeepin/deepin:25`), `RPM_BASE_IMAGE` (default `fedora:latest`)
and `APPIMAGE_BASE_IMAGE` (default `debian:12`; the GUI needs Qt >= 6.4, so older bases do not work).

- `deb`: `vwhdd` and `vwhdd-gui` .deb packages (`docker/Dockerfile`)
- `rpm`: `vwhdd` and `vwhdd-gui` .rpm packages from `packaging/rpm/vwhdd.spec` (`docker/Dockerfile.rpm`)
- `appimage`: one `vwhdd-<VERSION>-x86_64.AppImage` with the GUI, TUI via `--tui` (`docker/Dockerfile.appimage`)

Install and run:

```sh
sudo apt install ./dist/vwhdd_*.deb                 # Debian-based
sudo dnf install ./dist/vwhdd-*.rpm                 # Fedora / RPM-based
sudo ./dist/vwhdd-*-x86_64.AppImage                 # GUI (needs root for raw devices)
sudo ./dist/vwhdd-*-x86_64.AppImage --tui           # ncurses TUI
```

## Build locally

```sh
cmake -B build -DVWHDD_GUI=ON
cmake --build build -j
ctest --test-dir build
```

## Run

```sh
sudo vwhdd
```

The GUI is in the app menu. `pkexec` asks for the admin password.

## Warning

Write procedures destroy data: Remap (in bad sectors), Refresh (interrupted by power loss), zero-fill, HPA set,
Secure Erase (whole drive), and the copy destination.
Back up what is still readable before remapping a failing drive. Double-check the target device before running them.
