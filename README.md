# wappmenu

A Global Menu widget for KDE Plasma 6 whose menu bar works like the one on macOS:

```
   File Explorer   File  View  Go  Help          (desktop, nothing active)
   Kate   File  Edit  View  …                    (a window of Kate is active)
```

It is Plasma's own Global Menu (`org.kde.plasma.appmenu`) with two additions:

- **An application menu for every app.** Before the menus of the active app it puts a menu named
  after the app, in bold, with:
  - **About ‹App›**: the app's own About item, found in its menus (Help → About). Hidden when the
    app has none.
  - **Minimize**, **Maximize** or **Restore**, **Keep Above Others**: only those the window allows.
  - **Close Window**: closes the window, not the whole app.
- **A menu when no window is active.** When the desktop is clicked, or every window is closed or
  minimized, it shows the menu of [fexplorer](https://github.com/xhkzeroone/fexplorer), as macOS
  shows Finder's. The application menu is then named "File Explorer". Without fexplorer it
  behaves like Plasma's widget there and shows nothing.

The name and the window commands change together with the menus, never before them.

When another window becomes active (or none), the whole menu bar fades out, waits until the new
menus stop changing (300 ms, at most a second for an app slow to send its menu), then fades in:
the steps in between are never seen. A window opened behind the active one, a new title or a
click on the bar itself does not do this. The fades follow Plasma's animation speed.

### Long names

The name is first cut at a bracket, a spaced dash or a colon, then elided with "…" if it is
still too wide:

| App name | Shown |
|---|---|
| Kate (Advanced Text Editor) | Kate |
| GIMP - GNU Image Manipulation Program | GIMP |
| Steam: Big Picture | Steam |
| LibreOffice Writer | LibreOffice Writer |

## Requirements

Plasma 6.6 or later. The widget is built against the Plasma on the machine.

Build packages:

- Arch, CachyOS, Manjaro: `base-devel cmake extra-cmake-modules plasma-workspace libplasma`
- Ubuntu 26.04 or later: `g++ cmake extra-cmake-modules plasma-workspace-dev libplasma-dev
  libkf6windowsystem-dev libkf6i18n-dev libkf6config-dev qt6-base-dev qt6-declarative-dev`

## Install

```sh
git clone https://github.com/xhkzeroone/wappmenu.git
cd wappmenu
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
systemctl --user restart plasma-plasmashell
```

Then, on each panel: right-click → Add or Manage Widgets, add **Global Menu (fexplorer)** and
remove Plasma's **Global Menu**. On a macOS-like top panel it goes right after the launcher,
before the spacer.

Remove any widget that shows the active app's title, such as Mac Title Menu: the application menu
already shows the name, and both together show it twice.

Rebuild and install again after an upgrade to a new Plasma series (6.8 to 6.9, say). A widget
built for another series may not load.

### The menu when no window is active

Install [fexplorer](https://github.com/xhkzeroone/fexplorer) and start its menu process at login,
as its README says (`fexplorer-desktop-menu.service`). The widget finds it on the session bus at
`io.github.xhkzeroone.fexplorer.DesktopMenu`, path `/MenuBar`, and picks it up or drops it as the
process starts and stops: no restart of Plasma is needed.

## Settings

Right-click the widget → Configure:

- **Use single button for application menu** or **Show full application menu**: one button with
  every menu, or a button per menu. The application menu (the app's name in bold) is only in the
  full view.
- **Show menus for apps on different screens**: off, each panel shows the menu of the active
  window only when that window is on its own screen.

## Limits

- Apps that do not export their menu (many Electron apps, some GTK apps without
  `appmenu-gtk-module`) get no menu bar, the application menu included, as with Plasma's widget.
- An app whose first menu is already named after itself shows its name twice. KDE and GTK apps
  start with "File", so this is rare.
- On Wayland a menu opens only after real input on the panel: a menu cannot be opened by a
  script or a D-Bus call.

## Translations

The items of the application menu (About, Minimize, Maximize, Restore, Keep Above Others, Close
Window) have their own catalog, `wappmenu`, in `po/`: English and Vietnamese so far. The rest of
the widget uses the translations of Plasma's Global Menu. To add a language, copy
`po/vi/wappmenu.po` to `po/<code>/wappmenu.po`, translate the `msgstr` lines, then build and
install again.

## Source and licenses

From `applets/appmenu` and `libdbusmenuqt` of
[plasma-workspace](https://invent.kde.org/plasma/plasma-workspace) 6.8.4 (tag `v6.8.4`). The
additions are in `appmenumodel.cpp` and `appmenumodel.h` (search for `fallback` and `appMenu`),
and `appMenu` in `qml/main.qml` and `qml/MenuDelegate.qml`. To move to a newer Plasma, copy its
`applets/appmenu` and `libdbusmenuqt` and redo these changes.

The widget as a whole is under the GNU General Public License version 3 ([LICENSE](LICENSE)), the
one license every file allows. Each file keeps its own license, as in plasma-workspace, given in
its SPDX header: GPL-2.0-or-later, or GPL-2.0-only OR GPL-3.0-only, for the widget, and
LGPL-2.0-or-later for `libdbusmenuqt`.

## Uninstall

```sh
sudo rm /usr/lib/qt6/plugins/plasma/applets/io.github.xhkzeroone.globalmenu.so
sudo rm -f /usr/share/locale/*/LC_MESSAGES/wappmenu.mo
systemctl --user restart plasma-plasmashell
```

Then put Plasma's Global Menu back on the panel.
