# Folio, with a few extras

A fork of [Folio](https://github.com/omacom/folio), Omarchy's file manager, that adds what was missing for day-to-day use: **3D previews of glTF/GLB models, a preview pane next to the list, a resizable sidebar, pinned folders on top, an always-visible scroll bar and its own text size.** Everything else is upstream Folio, kept close to `omacom/folio` so updates rebase cleanly.

## What's new

| Feature | How it works |
|---|---|
| **3D preview for `.glb` / `.gltf`** | Press Space, or select a model with the preview pane open: the model turns in Qt Quick 3D. Drag to orbit, scroll to zoom, double-click for full screen and back (or Escape); in the details pane the model keeps at least half the height and the facts below scroll; its size shows in metres underneath. The file is read on a background thread with a spinner and progress bar, so the window never freezes, and stepping quickly through a folder skips the models you only pass over. In the details pane, the facts under the model list what the file says about itself: size, generator, copyright, glTF version, custom extras (nested blocks split into rows), extensions, and its vertex, triangle, mesh, material, texture and animation counts. |
| **Preview next to the list** | The list view (Ctrl+2) gets the same details pane the column view has: picture, first lines of text, facts and the Open button for the selected item. **Ctrl+I** shows or hides it, its edge drags to any width. |
| **Resizable sidebar** | Drag the line between sidebar and files. Double-click any of these lines to reset. Widths are remembered. |
| **Pinned folders first** | Pinned folders sit at the top of the sidebar, above Home's own folders. The keyboard cursor stays on its row when pins come and go. |
| **Scroll bar always visible** | Shown whenever there is something to scroll, not only while scrolling or hovering. |
| **Own text size** | `textSize=` in `~/.config/folio/folio.conf` sets Folio's size independently of the shell, so a large bar doesn't mean a huge file manager. |

## Install

```bash
sudo pacman -S --needed qt6-quick3d        # for the 3D preview
git clone -b anpassungen https://github.com/FloMaetschke/folio
cd folio && bin/build && bin/test
sudo install -m 755 build/folio /usr/local/bin/folio
```

`/usr/local/bin` comes before `/usr/bin` in the path, so Omarchy's launchers (Super+Shift+F) and folder links pick up the fork while the packaged Folio stays installed. To route "show in folder" and file dialogs to it as well, point the D-Bus services at it:

```bash
mkdir -p ~/.local/share/dbus-1/services
for f in /usr/share/dbus-1/services/*folio*; do
  sed 's#/usr/bin/folio#/usr/local/bin/folio#' "$f" > ~/.local/share/dbus-1/services/$(basename "$f")
done
```

To go back, remove `/usr/local/bin/folio` and those service files.

## Settings

All in `~/.config/folio/folio.conf` under `[General]`; the window writes the widths itself when you drag.

| Key | Meaning | Default |
|---|---|---|
| `textSize` | Text size in the shell's pixels (12 = Omarchy's default) | the shell's `[font] base-size` |
| `sidebarWidth` | Sidebar width in pixels, 0 = automatic | 0 |
| `listPreview` | Preview pane next to the list | true |
| `listPreviewWidth` | Its width in pixels, 0 = automatic | 0 |

## Where the changes live

| Path | Change |
|---|---|
| `src/ModelPreview.qml` | The 3D viewer: orbit camera, spinner, model details for the facts |
| `src/modelloader.cpp`, `src/third_party/cgltf.h` | Background glTF/GLB reader ([cgltf](https://github.com/jkuhlmann/cgltf), MIT): cancellable, reports progress and metadata |
| `src/previewer.cpp`, `src/PreviewWindow.qml`, `src/PreviewPane.qml` | Models get the `model` viewer, in the Space preview and the details pane |
| `src/FolderPane.qml` | Preview pane beside the list, Ctrl+I |
| `src/FolioSplitter.qml`, `src/Main.qml` | Draggable dividers, remembered widths |
| `src/Sidebar.qml` | Pinned section above Home |
| `src/FolioScrollBar.qml` | Scroll bar always shown |
| `src/theme.cpp` | `textSize` setting |

Known limits: Draco-, meshopt- and quantization-compressed models aren't decoded, only the base colour of materials is used (no normal or metallic maps), and animations don't play. The fork needs Qt Quick 3D (`qt6-quick3d`) to build.

The upstream README follows.

---

# Files

![Files showing a folder of photos in the grid](docs/grid.png)

Files (`folio`) is Omarchy's file manager. It's one quiet window that follows your Omarchy theme and language, works from the keyboard, and never crawls your home folder in the background: folders are read when you open them, and thumbnails are made when a tile needs one, shared with every other app through `~/.cache/thumbnails`.

- **Three views**: Finder-style columns, a list that opens folders in place as a tree, and a grid with real previews. Ctrl+1/2/3 switches.
- **Space previews** pictures, video, audio, PDFs, text and Markdown at full size, and the names inside archives, in their own window.
- **The sidebar** holds everything in your home folder, Folio-pinned folders, Recents, Trash with restore, your drives, and the machines on your tailnet, which open over SFTP.
- **Right-click** (or Alt+Enter) to open with another app, rename, duplicate, compress, share by Dropbox link, Taildrop or LocalSend, and delete. Copy and paste work with other apps, and nothing is ever overwritten.
- **Split** the window in two with Ctrl+Alt+N to move things between folders.
- **Plugins** add sidebar sections, Share entries and views; Tailscale, Dropbox and LocalSend are plugins too. [docs/plugins.md](docs/plugins.md) shows how to write one.

| Columns | Preview |
| --- | --- |
| ![The column view, four folders deep](docs/columns.png) | ![A photo in the preview window](docs/preview.png) |

## Keys

| Key | Does |
| --- | --- |
| Arrows, ⏎ | Move, open |
| Space | Preview |
| Backspace, Alt+← / Alt+→ | Up, back, forward |
| Ctrl+L | Type a path |
| Type a name | Show only what matches here |
| / | Search here and below |
| Ctrl+C / X / V | Copy, cut, paste |
| F2, Delete | Rename, move to the trash |
| Ctrl+Shift+N | New folder |
| Ctrl+P | Pin the folder |
| Ctrl+N, Ctrl+Alt+N | New window, split |
| Tab, Shift+Tab | Sidebar, panes and details |
| ? | Every other shortcut |

## Open and save dialogs

Files can also be the Open and Save dialog in other apps. `folio chooser` is a file chooser for xdg-desktop-portal, which apps like Firefox, Chromium and every Flatpak ask for their dialogs. To use it, put this in `~/.config/xdg-desktop-portal/hyprland-portals.conf`:

```ini
[preferred]
default=hyprland;gtk
org.freedesktop.impl.portal.FileChooser=folio
```

Then `systemctl --user restart xdg-desktop-portal`. A dialog is then a Files window, with a bar along the bottom for the name to save under, Cancel and the button that answers. When the app offers a choice of filters (Images, All files), they're under the funnel beside the view buttons, or Ctrl+F. ⏎ on a file or a double click picks it, Ctrl+⏎ answers from anywhere, and Escape or closing the window cancels.

Its windows have their own app id, `folio-chooser`, and open at 875×600, the size Omarchy gives its floating windows. To float and center them the way Omarchy does GTK's dialogs, add this to `~/.config/hypr/hyprland.lua`:

```lua
o.window("folio-chooser", { tag = "+floating-window" })
```

| Open | Save |
| --- | --- |
| ![Open, in Pictures with the app's Images filter](docs/chooser-open.png) | ![Save, with the name selected up to its extension](docs/chooser-save.png) |

Two things it leaves out. Some apps add their own choices to a dialog (an encoding, say); those aren't shown, and the app keeps its defaults. And the dialog isn't attached to the app's window: it opens as a window of its own, not over the app.


Files is C++ and Qt Quick. `bin/build` compiles it into `build/folio`, and `bin/test` runs the tests. Omarchy installs it from [omarchy-pkgs](https://github.com/omacom/omarchy-pkgs).

## License

Files is released under the [MIT License](LICENSE).
