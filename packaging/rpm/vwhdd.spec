%{!?ver:%{error: pass the version with --define "ver X"}}

Name:           vwhdd
Version:        %{ver}
Release:        1%{?dist}
Summary:        Disk drive diagnostic and recovery tool (Victoria-style TUI and CLI)
License:        GPL-3.0-only
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  pkgconf-pkg-config
BuildRequires:  ncurses-devel
BuildRequires:  qt6-qtbase-devel

Requires:       smartmontools
Recommends:     hdparm

%description
vwhdd is a diagnostic and recovery tool for block devices (HDD, SSD,
NVMe, SAS) with an ncurses interface in the style of Victoria/MHDD.
It provides surface read/verify tests with a latency map, zero-fill,
device copy with bad-block read strategies, SMART display and HPA
management.

This package also contains the command-line front end vwhdd-cli.

%package gui
Summary:        Qt6 graphical frontend for vwhdd
Requires:       %{name} = %{version}-%{release}
Requires:       polkit
Requires:       smartmontools
Recommends:     hdparm

%description gui
Graphical front end for the vwhdd disk diagnostic and recovery tool,
built with Qt6. Privileged device access is authorized through polkit.

%prep
%setup -q

%build
%cmake -G Ninja -DVWHDD_GUI=ON -DCMAKE_BUILD_TYPE=Release
%cmake_build

%install
%cmake_install

%check
%ctest

%files
%license COPYING LICENSE
%{_sbindir}/vwhdd
%{_sbindir}/vwhdd-cli

%files gui
%{_sbindir}/vwhdd-gui
%{_datadir}/applications/vwhdd-gui.desktop
%{_datadir}/polkit-1/actions/io.github.vwhdd.gui.policy
%{_datadir}/icons/hicolor/scalable/apps/vwhdd.svg

%changelog
* Wed Dec 09 2026 vwhdd maintainers <vwhdd@localhost> - 0.1.0-1
- Initial RPM packaging (vwhdd and vwhdd-gui)
