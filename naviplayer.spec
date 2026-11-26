Name:           naviplayer
Version:        0.1.0
Release:        1%{?dist}
Summary:        Plays random full albums from a Navidrome server

# Change this to the license you choose for the project (and update debian/copyright).
License:        MIT
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.21
BuildRequires:  gcc-c++
BuildRequires:  qt6-qtbase-devel >= 6.8
BuildRequires:  qt6-qtmultimedia-devel >= 6.8
BuildRequires:  desktop-file-utils

Requires:       hicolor-icon-theme

%description
A small desktop client for Navidrome that plays random full albums, each in
track order, and never repeats an album until every album on the server has
been played. It remembers the album, track and position across restarts, and
can be controlled from the system tray and the desktop's media controls (MPRIS).

%prep
%autosetup

%build
%cmake -DCMAKE_BUILD_TYPE=Release
%cmake_build

%install
%cmake_install

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/%{name}.desktop

%files
%doc README.md
%{_bindir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/scalable/apps/%{name}.svg

%changelog
* Fri Nov 20 2026 Your Name <you@example.com> - 0.1.0-1
- First package
