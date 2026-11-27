# Navidrome Player

A small music player that does one thing: it plays random **full albums**, each in
track order, and never repeats an album until every album has been played.

* **Albums from your music folders, a Navidrome server, or both.** Local folders can
  hold MP3, FLAC and Ogg (Vorbis and Opus) files. With both sources, an album found in
  both places plays only once per round.
* **Find a specific album** by album or artist name and play it now or next, without
  breaking the no-repeat rotation.
* **Carries on where it left off.** Close the app, or reboot, and it resumes the same
  album, track and position.
* **Controls everywhere:** the window, a tray icon, and on Linux the desktop's media
  controls and media keys (MPRIS).
* **Light, dark or automatic theme.**

Written in C++ with Qt 6.8+ and TagLib 2. Runs on Linux (KDE, GNOME, Xfce, Hyprland,
Sway…) and Windows.

## Contents

* [Build dependencies](#build-dependencies)
* [Build and run (Linux)](#build-and-run-linux)
* [Build on Windows](#build-on-windows)
* [Packages: Arch, RPM, DEB](#packages)
* [First run](#first-run)
* [Settings](#settings)
* [Local music folders](#local-music-folders)
* [How the album rotation works](#how-the-album-rotation-works)
* [Finding an album](#finding-an-album)
* [Controls](#controls)
* [Where things are kept](#where-things-are-kept)
* [Project layout](#project-layout)

## Build dependencies

| System | Command |
|---|---|
| Arch / Omarchy | `sudo pacman -S --needed base-devel cmake qt6-base qt6-multimedia qt6-multimedia-ffmpeg taglib` |
| Fedora 41+ | `sudo dnf install cmake gcc-c++ qt6-qtbase-devel qt6-qtmultimedia-devel taglib-devel` |
| Debian 13 / Ubuntu 26.04+ | `sudo apt install build-essential cmake pkgconf qt6-base-dev qt6-multimedia-dev libtag-dev` |
| openSUSE Leap 16 / Tumbleweed | `sudo zypper install cmake gcc-c++ qt6-base-devel qt6-multimedia-devel taglib-devel` |

Qt Multimedia plays audio through a backend plugin (FFmpeg is the default). If the app
runs but you hear nothing and the status bar shows playback errors, install your
distribution's Qt Multimedia FFmpeg plugin package. On Arch that's
`qt6-multimedia-ffmpeg`, listed above.

## Build and run (Linux)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/naviplayer
```

Install system-wide (adds the menu entry and icon):

```bash
sudo cmake --install build
```

### Install for your user only (`~/.local`)

No root needed. Use a separate build folder so it doesn't mix with a system-wide build:

```bash
cmake -B build-user -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build-user -j
cmake --install build-user
```

This installs:

* the program to `~/.local/bin/naviplayer`
* the menu entry to `~/.local/share/applications/naviplayer.desktop`
* the icon to `~/.local/share/icons/hicolor/scalable/apps/naviplayer.svg`

The menu entry points at the full path of the program, so it works even if
`~/.local/bin` isn't in your `PATH`. If the app doesn't show up in the launcher straight
away, log out and back in. To start it from a terminal by name, `~/.local/bin` needs to
be in your `PATH`. Fedora sets that up by default; elsewhere add
`export PATH="$HOME/.local/bin:$PATH"` to `~/.bashrc`.

To uninstall, remove the files the install step recorded:

```bash
xargs rm -v < build-user/install_manifest.txt
```

Your settings and play position (see [Where things are kept](#where-things-are-kept))
are not removed.

## Build on Windows

1. Install Qt 6.8 or newer with the online installer, choosing the MSVC kit and the
   **Qt Multimedia** module. Also install Visual Studio 2022 (Desktop C++ workload).
2. Install TagLib with [vcpkg](https://vcpkg.io): `vcpkg install taglib:x64-windows`.
3. In a "x64 Native Tools" command prompt:
   ```bat
   cmake -B build -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64 ^
         -DCMAKE_TOOLCHAIN_FILE=C:\vcpkg\scripts\buildsystems\vcpkg.cmake
   cmake --build build --config Release
   C:\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe build\Release\naviplayer.exe
   ```
   `windeployqt` copies the Qt DLLs and plugins next to the .exe (vcpkg copies
   TagLib's DLL there too), so the `build\Release` folder can be zipped and copied to
   another PC.

## Packages

Everything needed to build packages is in the `packaging/` folder:

| File | What it's for |
|---|---|
| `packaging/arch/PKGBUILD` | Arch Linux / Omarchy package |
| `packaging/rpm/naviplayer.spec` | RPM package (Fedora) |
| `packaging/debian/` | DEB package (Debian, Ubuntu) |
| `packaging/make-tarball.sh` | Makes the source tarball the Arch and RPM packages are built from |
| `packaging/build-deb.sh` | Builds the DEB package |

`make-tarball.sh` packs the files **committed** in git, so commit your changes before
building a package.

Before publishing packages, set your name, email and license in
`packaging/rpm/naviplayer.spec`, `packaging/debian/control`,
`packaging/debian/changelog`, `packaging/debian/copyright` and
`packaging/arch/PKGBUILD` (they currently say "Your Name" and MIT). When you release a
new version, bump it in `CMakeLists.txt`, the spec (plus a `%changelog` entry),
`packaging/debian/changelog` and `pkgver` in the `PKGBUILD`.

### Arch Linux / Omarchy

```bash
sudo pacman -S --needed base-devel cmake qt6-base qt6-multimedia qt6-multimedia-ffmpeg taglib

cd naviplayer   # the project folder
mkdir -p /tmp/naviplayer-pkg
cp packaging/arch/PKGBUILD /tmp/naviplayer-pkg/
packaging/make-tarball.sh /tmp/naviplayer-pkg
cd /tmp/naviplayer-pkg
makepkg -si
```

`makepkg -si` builds the package, installs any missing dependencies (`-s`) and then
installs the package itself (`-i`). The package file,
`naviplayer-0.1.0-1-x86_64.pkg.tar.zst`, stays in `/tmp/naviplayer-pkg`. You can
install it on another Arch machine with
`sudo pacman -U naviplayer-0.1.0-1-x86_64.pkg.tar.zst`, and remove it with
`sudo pacman -R naviplayer`. Building in a separate folder keeps makepkg's working
folders out of the project.

### RPM (Fedora 41+)

```bash
sudo dnf install rpm-build cmake gcc-c++ qt6-qtbase-devel qt6-qtmultimedia-devel taglib-devel desktop-file-utils

cd naviplayer   # the project folder
packaging/make-tarball.sh ~/rpmbuild/SOURCES
rpmbuild -ba packaging/rpm/naviplayer.spec
sudo dnf install ~/rpmbuild/RPMS/x86_64/naviplayer-0.1.0-1.*.x86_64.rpm
```

The binary package ends up in `~/rpmbuild/RPMS/x86_64/` and the source package in
`~/rpmbuild/SRPMS/`. The spec uses Fedora's package names; on openSUSE the build
dependencies are called `qt6-base-devel`, `qt6-multimedia-devel` and `taglib-devel`.

### DEB (Debian 13+, Ubuntu 26.04+)

On a Debian or Ubuntu machine:

```bash
sudo apt install build-essential debhelper cmake pkgconf libgl-dev qt6-base-dev qt6-multimedia-dev libtag-dev

cd naviplayer   # the project folder
packaging/build-deb.sh
sudo apt install ./naviplayer_0.1.0_amd64.deb
```

`dpkg-buildpackage` expects a `debian/` folder at the top of the source tree, so
`build-deb.sh` builds in a temporary copy of the project with `packaging/debian`
copied there. The finished `.deb` is put in the folder you ran it from.

To build the `.deb` from Fedora (or any machine with Podman), use a Debian container:

```bash
cd naviplayer
podman run --rm -v "$PWD":/src:Z -w /src debian:trixie bash -c '
  apt-get update &&
  apt-get install -y --no-install-recommends build-essential debhelper cmake pkgconf libgl-dev qt6-base-dev qt6-multimedia-dev libtag-dev &&
  packaging/build-deb.sh'
```

Use `ubuntu:26.04` instead of `debian:trixie` for an Ubuntu package. Docker works the
same way: replace `podman` with `docker` and drop the `:Z`.

## First run

The settings dialog opens automatically.

1. On the **Music** tab, choose where albums come from: your music folders, your
   Navidrome server, or both.
2. For music folders, click **Add folder…** and pick the folders with your music.
3. For a Navidrome server, open the **Navidrome** tab, enter the server address (for
   example `https://music.example.com`), your username and password, and press
   **Test connection**.
4. Press **Save**.

The app reads the album lists and starts the first album. A first scan of a large
music folder can take a minute or two; the status bar shows its progress.

## Settings

**Music**

* **Play albums from:** *My music folders* (the default), *My Navidrome server*, or
  *Both*. A setup from before local folders were supported keeps using Navidrome until
  you choose here.
* **When an album is in both places** (only with *Both*): *Play the local copy* (the
  default), *Play the Navidrome copy*, or *Play both copies*.
* **Music folders:** the folders to scan, with **Add folder…** and **Remove**.
* **Album rotation:** progress through the current round, **Check for new albums**
  (re-reads the server's album list and rescans the folders), and **Start a new round**.

**Navidrome**: the server address, username and password, and **Test connection**. The
password itself is never saved, only a login token made from it. Leave the fields
empty if you only play from music folders; clearing them removes the saved login.

**General**

* **Theme:** *Automatic* (follows the desktop's light or dark setting), *Light* or *Dark*.
* **When the app starts:** resume where you left off, or restore the album and track
  but stay paused.
* **Window and tray icon:** keep playing when the window is closed, start hidden in the
  tray, and middle-click the tray icon to play or pause.

## Local music folders

* The app scans the folders you add, and every folder below them, for `.mp3`, `.flac`,
  `.ogg`, `.oga` and `.opus` files. The scan runs in the background.
* Files are grouped into albums by their **album artist + album** tags, so multi-disc
  albums stay together even when the discs are in separate folders. Files without an
  album artist tag are grouped by album title within their folder (a `CD1` or
  `Disc 2` folder counts as part of the album in the folder above it). Files with no
  album tag at all are grouped by folder.
* Tracks play in disc, then track-number order.
* Covers come from a `cover`, `folder`, `front`, `album` or `albumart` image (`.jpg` or
  `.png`) in the album's folder, or else from the picture embedded in the first file.
* The first scan reads every file. The results are cached, so later scans (at startup,
  every 6 hours, and with **Check for new albums**) only re-read files that changed.
* With *Both* sources, an album counts as being in both places when its album artist
  and title match the Navidrome album's.
* A file that can't be played is skipped. The window shows whether the current album
  is local or from Navidrome; hover over a local album's title to see its folder.

## How the album rotation works

All the albums from the sources you chose go into one shuffled "deck". Albums are drawn
from the top, and a skipped album counts as played. When the deck runs out, a new round
starts with a fresh shuffle, so no album repeats until every album has been played.

The album lists are re-read at startup and every 6 hours. New albums are slipped into
random positions in the unplayed part of the deck, and removed ones are dropped. If the
server can't be reached, its albums stay in the deck from the last list it sent.

## Finding an album

Open **Player → Find album…** (Ctrl+F), the **Find album…** button above the track
list, or **Find album…** in the tray menu, and type part of an album or artist name.

* The search ignores accents and capital letters ("beyonce" finds "Beyoncé"), and the
  words can be in any order ("blue miles" finds *Kind of Blue* by Miles Davis).
* It lists the albums in the rotation, so it follows your **Play albums from** and
  **When an album is in both places** settings. With an empty search box it lists
  every album, by artist.
* Use the arrow keys to pick a result, then:
  * **Play now** (or Enter, or double-click): the album starts straight away and
    counts as played this round. The album it interrupts doesn't count as played: it
    goes back to a random place among this round's remaining albums.
  * **Play next**: the album starts when the current one ends, and then counts as
    played. The window shows it under "Up next", and **Player → Cancel "Up next"**
    removes it. It's remembered if you quit the app.
* When the chosen album ends, the random rotation carries on.
* New albums show up in the search after the next library update (at startup, every
  6 hours, or with **Check for new albums** in Settings).

## Controls

* **Window:** previous track, play/pause, next track, next album, seek bar and volume.
  Double-click a track to jump to it. "Previous" restarts the current track if it has
  played for more than 3 seconds (and always on the album's first track); press it
  again to go back a track. It never goes back to the previous album.
  Shortcuts: Space (play/pause), Ctrl+← (previous track), Ctrl+→ (next track),
  Ctrl+Shift+→ (next album), Ctrl+F (find album), Ctrl+, (settings), Ctrl+Q (quit).
* **Tray icon:** left-click shows or hides the window, middle-click plays or pauses
  (can be turned off), right-click opens the menu.
* **Linux media controls (MPRIS):** the GNOME top bar, KDE's media widget, `playerctl`
  and the keyboard's media keys all work. On GNOME without the AppIndicator extension
  there's no tray icon, but these controls still work, and closing the window
  minimizes it instead of hiding it.

## Where things are kept

| What | Linux | Windows |
|---|---|---|
| Settings and login token | `~/.config/naviplayer/naviplayer.conf` | Registry, `HKCU\Software\naviplayer` |
| Play order and position | `~/.local/share/naviplayer/naviplayer/state.json` | `%APPDATA%\naviplayer\naviplayer\state.json` |
| Local music tag cache | `~/.local/share/naviplayer/naviplayer/library.json` | `%APPDATA%\naviplayer\naviplayer\library.json` |
| Last Navidrome album list | `~/.local/share/naviplayer/naviplayer/navidrome-albums.json` | `%APPDATA%\naviplayer\naviplayer\navidrome-albums.json` |
| Current album cover | `~/.cache/naviplayer/naviplayer/` | `%LOCALAPPDATA%\naviplayer\naviplayer\cache\` |

The password is never stored. The app keeps the Subsonic login token
(`md5(password + salt)`) instead, in a file only your user can read. Deleting
`state.json` starts a fresh shuffle; deleting `library.json` makes the next scan
re-read every local file.

## Project layout

| Path | Contents |
|---|---|
| `src/` | The application source code |
| `data/` | Menu entry template and icon, installed by CMake |
| `packaging/` | Arch, RPM and DEB packaging, and the helper scripts |
| `CMakeLists.txt` | Build definition |
