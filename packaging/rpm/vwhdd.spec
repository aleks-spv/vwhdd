# rpmbuild --without gui: vwhdd (TUI/CLI) only, no Qt build dependency.
%bcond_without gui

%{!?ver:%{error: pass the version with --define "ver X"}}

Name:           vwhdd
Version:        %{ver}
Release:        1%{?dist}
Summary:        Disk drive diagnostic and recovery tool (TUI and CLI)
License:        GPL-3.0-only
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  pkgconf-pkg-config
BuildRequires:  ncurses-devel
%if %{with gui}
BuildRequires:  qt6-qtbase-devel
%endif

Requires:       smartmontools
Recommends:     hdparm
Recommends:     nvme-cli
Recommends:     sg3_utils

%description
vwhdd is a diagnostic and recovery tool for block devices (HDD, SSD,
NVMe, SAS) with an ncurses interface: surface block map, bad sector repair, SMART.
It provides surface read/verify tests with a latency map, zero-fill,
device copy with bad-block read strategies, SMART display and HPA
management.

This package also contains the command-line front end vwhdd-cli.

%if %{with gui}
%package gui
Summary:        Qt6 graphical frontend for vwhdd
# self-contained: also ships the TUI/CLI, so it replaces the plain vwhdd package
Provides:       %{name} = %{version}-%{release}
Conflicts:      %{name}
Requires:       polkit
Requires:       smartmontools
Recommends:     hdparm
Recommends:     nvme-cli
Recommends:     sg3_utils

%description gui
Graphical front end for the vwhdd disk diagnostic and recovery tool,
built with Qt6. Privileged device access is authorized through polkit.
%endif

%prep
%setup -q

%build
%cmake -G Ninja -DVWHDD_GUI=%{?with_gui:ON}%{!?with_gui:OFF} -DCMAKE_BUILD_TYPE=Release
%cmake_build

%install
%cmake_install

%check
%ctest

%files
%license COPYING LICENSE
%{_sbindir}/vwhdd
%{_sbindir}/vwhdd-cli

%if %{with gui}
%files gui
%license COPYING LICENSE
%{_sbindir}/vwhdd
%{_sbindir}/vwhdd-cli
%{_sbindir}/vwhdd-gui
%{_datadir}/applications/vwhdd-gui.desktop
%{_datadir}/polkit-1/actions/io.github.vwhdd.gui.policy
%{_datadir}/icons/hicolor/scalable/apps/vwhdd.svg
%endif

%changelog
* Wed Dec 09 2026 vwhdd maintainers <vwhdd@localhost> - 0.1.0-1
- Initial RPM packaging (vwhdd and vwhdd-gui)
