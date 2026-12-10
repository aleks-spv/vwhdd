<div align="center">

<img src="data/vwhdd.svg" width="96" alt="vwhdd logo">

# vwhdd

**HDD / SSD / NVMe / SAS diagnostics for Linux**

Surface scan with a latency block map, bad sector remap, SMART, self-tests, drive passport and Secure Erase.
Two front ends: a Qt6 desktop app and a fast ncurses TUI for servers and rescue shells.

![License: GPL v3](https://img.shields.io/badge/license-GPLv3-blue.svg)
![Platform: Linux](https://img.shields.io/badge/platform-Linux-informational.svg)
![Qt6](https://img.shields.io/badge/GUI-Qt6-41cd52.svg)
![ncurses](https://img.shields.io/badge/TUI-ncurses-lightgrey.svg)
[![Website](https://img.shields.io/badge/website-aleks--spv.github.io%2Fvwhdd-7aa2f7.svg)](https://aleks-spv.github.io/vwhdd/)
![Packages](https://img.shields.io/badge/packages-deb%20%7C%20rpm%20%7C%20AppImage-orange.svg)

<img src="docs/screenshots/gui-surface.png" alt="vwhdd GUI: surface scan with block map, speed graph and bad block list" width="900">

</div>

## Why vwhdd

Checking a disk surface usually means Windows or a DOS boot disk. If you know Victoria or MHDD, you will
feel at home; vwhdd is a native Linux tool with its own take on the job: pick a drive, run a read test, watch every block light up by
access time, and fix weak sectors right away. No Wine, no boot disks.

## Features

| | |
|---|---|
| **Surface scan** | Read test with a block map colored by latency: <5 / <20 / <50 / <150 / <500 / ≥500 ms and errors. Live speed graph, progress, ETA, bad block list. |
| **Remap** | *Read test* with the **Bad blocks** switch: Ignore (read only) / Remap / Erase / Refresh. Remap: unreadable physical sectors are rewritten so the drive reallocates them, then verified. Readable data is never touched in this mode. SAS drives with automatic reassignment off get SCSI REASSIGN BLOCKS. |
| **Erase / Refresh** | *Erase* zero-fills a failed 128 KiB block; *Refresh* reads every block and writes the same data back to revive weak sectors. |
| **Scan order** | Forward, backward or butterfly; any start and end LBA. |
| **Passport** | Model, firmware, WWN, LBA48 capacity, sector size, rpm, SATA speed, NCQ, SMART / AAM / APM / HPA / DCO / TRIM, security state. |
| **SMART** | Attributes with critical ones highlighted (5, 10, 184, 187, 188, 196–199, 201), SSD wear and flash failures (171, 172, 177, 181, 182, 202, 231–233), NVMe health log with spare and wear levels, SAS grown defects and error counters. |
| **Self-tests** | Short, extended and conveyance tests with progress, abort and the self-test log. |
| **Drive settings** | APM, AAM, write cache and read look-ahead. |
| **Secure Erase / Sanitize** | ATA Secure Erase (normal / enhanced, frozen / locked checks, automatic password cleanup), NVMe Format (user data / crypto erase, keeps the LBA format) and Sanitize (block / crypto / overwrite), SCSI Sanitize for SAS. Only methods the drive supports are offered. |
| **Any sector size** | 512, 512e and 4Kn drives: logical / physical block size is detected and shown. |
| **More** | HPA view and set, zero-fill, device copy with bad-block read strategies, saved text reports. |

## Screenshots

<table>
<tr>
<td width="50%"><img src="docs/screenshots/gui-smart.png" alt="SMART attributes"><br><b>SMART</b> – health badge and attributes, problems highlighted</td>
<td width="50%"><img src="docs/screenshots/gui-passport.png" alt="Drive passport"><br><b>Passport</b> – everything the drive reports about itself</td>
</tr>
<tr>
<td><img src="docs/screenshots/gui-self-tests.png" alt="SMART self-tests"><br><b>Self-tests</b> – run, watch and abort, with the test log</td>
<td><img src="docs/screenshots/gui-advanced.png" alt="Drive settings and Secure Erase"><br><b>Advanced</b> – APM / AAM / cache and Secure Erase</td>
</tr>
</table>

**Terminal UI** – the same scan in any terminal, over SSH or from a rescue system:

<img src="docs/screenshots/tui-scan.svg" alt="vwhdd ncurses TUI during a read test with remap" width="900">

## Install

Download a package from the [Releases page](https://github.com/aleks-spv/vwhdd/releases/latest), or build one yourself (see below).

```sh
sudo apt install ./vwhdd-gui_*.deb      # Debian, Ubuntu, deepin: GUI + TUI + CLI
sudo dnf install ./vwhdd-gui-*.rpm      # Fedora, RHEL-like: GUI + TUI + CLI
chmod +x vwhdd-*-x86_64.AppImage        # any distro
```

Install **one** package: `vwhdd-gui` already contains the TUI and CLI and replaces `vwhdd`.

**Headless server?** Install the `vwhdd` package instead (TUI + CLI). It depends on ncurses and smartmontools,
nothing graphical. Or grab the small `vwhdd-tui-*-x86_64.AppImage`, which has no Qt inside.

Runtime tools: `smartmontools` (required); recommended `hdparm` (ATA settings and Secure Erase),
`nvme-cli` (NVMe Format / Sanitize) and `sg3-utils` (SAS Sanitize and sector reassign).

## Run

| | |
|---|---|
| GUI | from the application menu, or `pkexec vwhdd-gui` |
| TUI | `sudo vwhdd` |
| AppImage | `sudo ./vwhdd-*-x86_64.AppImage` (GUI), add `--tui` for the terminal UI |

Raw disk access needs root. The GUI asks for the admin password through polkit.

## Build packages

```sh
./build-packages.sh [deb|rpm|appimage|all] [--tui-only]   # default: all, with GUI
```

`--tui-only` builds without Qt at all: only the `vwhdd` .deb/.rpm and `vwhdd-tui-<VERSION>-x86_64.AppImage`.

Needs Docker with buildx. Output goes to `dist/`. Base images can be overridden with
`DEB_BASE_IMAGE` (default `linuxdeepin/deepin:25`), `RPM_BASE_IMAGE` (default `fedora:latest`)
and `APPIMAGE_BASE_IMAGE` (default `debian:12`; the GUI needs Qt ≥ 6.4).

- `deb`: `vwhdd` (TUI + CLI) and `vwhdd-gui` (GUI + TUI + CLI) (`docker/Dockerfile`)
- `rpm`: `vwhdd` and `vwhdd-gui`, same split, from `packaging/rpm/vwhdd.spec` (`docker/Dockerfile.rpm`)
- `appimage`: one `vwhdd-<VERSION>-x86_64.AppImage` with GUI and TUI (`docker/Dockerfile.appimage`)

### Versions and upgrades

Versions follow [SemVer](https://semver.org) and releases are git tags `vX.Y.Z`:

| Build from | Version |
|------------|---------|
| the tag `v0.2.0` | `0.2.0` |
| 5 commits after it | `0.2.0+r5.g1a2b3c4` |
| uncommitted changes | `0.2.0+r5.g1a2b3c4.dirty20261210120000` |
| a tarball without git | contents of `VERSION` |

The same string goes into the packages, `vwhdd --version`, the TUI header and the GUI window title.
Every commit raises it automatically, so installing a newer package upgrades the old one:

```sh
sudo apt install ./dist/vwhdd-gui_*.deb   # deb: upgrades in place (or ./dist/vwhdd_*.deb for TUI only)
sudo dnf install ./dist/vwhdd-gui-*.rpm   # rpm: same
```

`dist/` keeps only the latest build of each format.

To release: `./release.sh 0.2.0` (fix → bump Z, feature → Y, breaking change → X). It checks the
tree is clean and the number is newer, writes `VERSION`, commits and creates the tag `v0.2.0`;
push it with `git push origin v0.2.0`. A one-off override: `VWHDD_VERSION=1.0.0 ./build-packages.sh`.

## Build from source

Dependencies (Debian names): `cmake`, `ninja-build`, `g++`, `pkgconf`, `libncurses-dev`, `qt6-base-dev`.

```sh
cmake -B build -G Ninja -DVWHDD_GUI=ON     # -DVWHDD_GUI=OFF: TUI and CLI only
cmake --build build
ctest --test-dir build
```

## ⚠️ Warning

Write operations destroy data: Remap (in bad sectors), Refresh (if interrupted by power loss), Erase,
zero-fill, HPA set, Secure Erase (the whole drive) and the copy destination. Every one of them asks you
to type the device name first. **Back up what is still readable before you touch a failing drive**, and
double-check the target.

## Credits

vwhdd is a fork of [whdd](https://github.com/whdd/whdd) by its authors, licensed under GPLv3.
Inspired by Victoria by Sergei Kazansky and MHDD by Dmitry Postrigan.
