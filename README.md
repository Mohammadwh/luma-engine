# Luma Eclipse

**0.10.3 · Experimental Wayland desktop for Linux**

[راهنمای فارسی](docs/guide-fa.md) · [Luma Studio 0.2](#luma-studio-02) · [Contributing](CONTRIBUTING.md)

## Install on Arch Linux x86_64

Start from an installed, bootable Arch system with internet, working graphics drivers and a regular account with sudo access. For NVIDIA install the appropriate kernel driver and enable DRM modesetting before starting the desktop. Keep an existing session or a TTY available for recovery.

```bash
sudo pacman -Syu --needed git
git clone https://github.com/Mohammadwh/luma-engine.git
cd luma-engine
./scripts/install-arch.sh
```

The installer performs a full system update, installs [official packages](scripts/arch-packages.txt), builds as your regular user and runs the desktop tests before installing the session. Allow several GB of free space. It enables SDDM and graphical boot when no display manager is configured, Bluetooth, and NetworkManager unless iwd or systemd-networkd is enabled. Review the script first if you already manage these services. It does not reboot or change the current session. Reboot when ready and select **Luma (Eclipse 0.10.3)**. For a terminal-only boot use `sudo systemctl set-default multi-user.target` from a TTY. This project is experimental. Device support depends on the kernel and graphics driver.

- Luma Terminal uses graphical GTK tabs and a separate VTE shell per tab. Use **+** or Ctrl+T for a new tab, Ctrl+Tab and Ctrl+Shift+Tab to switch, Ctrl+Shift+W to close. Existing Kitty settings are preserved.
- Add **Good Night** or **Line Visualizer** under Personalization → Desktop widgets. The waveform reads only the playback monitor while visible and keeps no audio files.
- **Settings → Terminal** changes the Fastfetch logo. A fresh account gets the bundled Luma logo and a system summary in every new tab, without modifying shell startup files. Set `LUMA_FETCH=0` before starting Luma Terminal to opt out. Existing Fastfetch shell hooks control their own output. For a custom hook, pass `--data-raw "$LUMA_FETCH_LOGO" --pipe false` to Fastfetch only when that variable is nonempty.
- **Good Night** and **Line Visualizer** are local widgets. They use the system clock and the default playback monitor. Audio visualization requires a running PipeWire/PulseAudio session. The online store can query the Ryoku and Omarchy catalogs when available. No Ryoku packages, shell files, accounts or background processes are required for the desktop, terminal or built-in widgets.
- **Personalization → QuickShell** manages local profiles and creates clocks with adjustable placement, time and date, color, size, background, margins and corners. Choose Apply design above to update an unmodified Luma clock. Review third-party shell.qml before launching.
- The standalone desktop does not need Ryoku or CachyOS. The online gallery imports supported designs into Luma renderers and does not execute remote shell code.


![Eclipse 0.6.0 clipboard history in a private test session](docs/clipboard.jpg)

Eclipse runs its own Rust compositor and a Qt 6 desktop shell. It includes four workspaces, a taskbar, an application launcher, Files, Photos, Settings and a procedurally generated wallpaper. The session starts independently of Hyprland and Luma Studio.

**Try it in a window first.** The native `--tty-udev` session is experimental. The automated tests exercise a separate nested output. The default build lacks a working lock screen. Keep your existing login session available for daily use.

## Build and run

Install these dependencies for Eclipse. The root CMake project builds the separate Studio application.

- C and C++20 compilers, the Wayland client development files, `wayland-scanner`, CMake 3.22+, Ninja, pkg-config, GIO Unix development files (`gio-unix-2.0`), libarchive 3.5+ development files (`libarchive` on Arch, `libarchive-dev` on Debian), LayerShellQt development files and Qt 6.6+ with DBus, WaylandClient, QML, Quick, Quick Controls, SVG and Qt Test. Include the QtCore, QtQuick.Dialogs and Qt.labs.folderlistmodel QML modules. Install the Qt image format plugins for WebP and TIFF.
- Rust and Cargo. The compositor pins [Smithay](https://github.com/Smithay/smithay) 0.7.0. Install development files for Wayland, EGL, Vulkan, DRM, GBM, libudev, libinput, libxkbcommon, libseat and Pixman. Window previews also require the Cairo, Pango, PangoCairo and GObject shared libraries. Install the US and Iranian keymaps from xkeyboard-config.
- Install `dbus-update-activation-environment` for D-Bus and systemd user services, and `Xwayland` for X11 clients. Native Wayland apps work without Xwayland. Install `xdg-desktop-portal` and `xdg-desktop-portal-gtk`. Luma provides the file chooser and keeps GTK available for other portal interfaces.
- Python 3, PyGObject, GTK 3 and VTE 2.91 (vte3 on Arch) for Luma Terminal. Set LUMA_TERMINAL=kitty to use Kitty instead. The integration tests also require Weston with its headless backend and Python 3. Install wl-clipboard to enable the optional clipboard read-back test. Eclipse serves the clipboard itself.

From the repository root, build a local stage, test it, then start a nested session from your graphical desktop.

```sh
scripts/build-session.sh
CARGO_TARGET_DIR="$PWD/build-session/rust" cargo test --locked --release --manifest-path compositor/Cargo.toml
scripts/test-session.sh build-session/stage
build-session/stage/bin/luma-compositor --winit
```

The default stage is `$PWD/build-session/stage`. In nested mode the host may intercept shortcuts. Files operates on your real folders. Type `cmd` in the address bar and press Enter to open a terminal there. Settings shows read-only display information.

### Snap layouts and glass

With a resizable window active, press **Super+Z**. Hover a zone or use the arrow keys or **Tab** to preview it. Click or press **Enter** to place the window. **Esc** cancels. Drag a title bar to the top edge to reveal the same strip. Move onto a zone before releasing. Dropping on the top edge itself maximizes the window. The six layouts offer halves, a wide and narrow pair, three panes, thirds, quarters and maximize. Clients can enforce minimum sizes. The remaining zones stay available for manually placing the other windows.

Open **Settings → Personalization → Colors & themes** to enable **Liquid glass**. **Glass intensity** controls the material on both Luma and normal application windows. Adjust **Frost** and **Edge lighting** to soften the background and change the rim highlights. For a glass bar alone, select **Taskbar → Finish → Liquid glass** with the global switch off.

The compositor builds a reduced-resolution view of the layers behind each glass surface in GPU memory. Changes in underlying windows, their positions and stacking order update the refraction. Bright controls and text keep more of their original colors. Fullscreen clients bypass this effect. If GPU rendering fails, applications keep their usual surfaces. Turn glass off when color fidelity matters or you need to hide a window behind another.

### Accounts, desktop widgets and login

- In **Settings → Accounts → Add account**, enter a Linux username and an optional full name. Approve the creation of a standard local account through AccountsService, then choose **Set password** for the new user. Use **Change password** for your own account. Check the result in the terminal before closing it, then refresh Accounts. Passwords go directly to the system `passwd` program. The desktop never receives them. Both operations are disabled in private previews.
- Press **Ctrl+K** in Settings to find pages in English or Persian. Home links to common controls, Personalization, Store and default apps.
- **Personalization → Background** includes five images. Under **Online**, search Wikimedia Commons or the fallback dharmx/walls collection. Click a photo to download and use it, or click **+** to add it to the selected collection. Open the source for attribution and usage information. Downloads stay in `$XDG_DATA_HOME/luma/wallpapers`.
- **Collections** lets you create, rename, reorder and remove local picture lists. Removing a reference keeps the original file. Pick at least two readable pictures and turn on **Slideshow**. The default interval is ten minutes. Choosing a picture manually pauses playback. The shell reads `~/.config/luma/wallpaper-collections.json` even after you close Settings.
- **Personalization → QuickShell** manages the Quick settings tile grid, labels, size and sliders. It also lists local Quickshell profiles from `~/.config/quickshell` and can create an editable clock. Only run profiles you trust. Launching requires the external `qs` or `quickshell` program. Profiles can execute commands as your user.
- In **Files → This PC**, browse your user folders, mounted volumes, free space and available partitions. Opening an unmounted volume requests a mount via `udisksctl` when available. Simply browsing the page does not mount drives.
- **Personalization → Desktop widgets** has 26 built-in choices grouped by purpose, with search in English and Persian. Add up to 16 cards. Use the preview or arrow keys to position them. Select one to replace, remove, resize or recolor it. All editing and playback controls live here, and the wallpaper ignores clicks. **Browse Store** opens the unified **Widgets** category. Filter by **Built-in** for offline designs. Capture Conveyor shows recent screenshots with open, reveal and copy-path actions in the editor. It has no OCR or dependency on Omarchy or Ryoku.
- The gallery includes native interpretations of the Ryoku desktop widgets. Choose a world time zone, a photo, a decorative shape or an editable headline. The converter saves a separate copy. Tasks and upcoming events are local lists. The timer is a visual countdown. Screen time counts activity during this session while the widget is on the desktop, excluding sleep and reported idle or locked periods. It does not collect per-app history.
- Choose a city and click **Enable** to request weather from Open-Meteo. The news ticker also requires **Enable** for each source. Choose **Disable** to withdraw access for that source. Shared profile exports omit picture paths, tasks, events, feed choices and the user card name, and reset running timers. Notes and decorative text are included. Keep these free of private information when sharing.
- In **Personalization → Store**, browse **All** or choose a category such as **Login screens**, **Clocks** or **Styles**. Each category combines matching items from all catalogs. Narrow windows put extra categories under **More categories**. Search also recognizes Persian category names. In **Styles**, use **Apply theme** on a built-in palette. This resets custom surface and accent colors. **Undo** restores your previous colors. Use **All tags** to narrow a category or search within results. Scroll to load the next images automatically. Open **Preview** for the publisher image and description. Use **Back to results** to resume at the same position.
- A supported widget can also show its **Luma preview**. **Get & add** adds the native widget. **Get style** imports a login design for review. Only designs that Luma can add or apply appear in results. Luma never runs downloaded plugin code. If no screenshot is published, the description and any available local preview remain accessible. The grid uses static posters. Open a supported animated preview (GIF, animated WebP or APNG) to play it automatically. Motion previews loop silently without controls. Supported video previews require FFmpeg. Leaving the details page stops playback. Login backgrounds imported with **Get style** remain still images. The catalog is cached for 12 hours. Images are requested from the provider on demand and cached separately under `$XDG_CACHE_HOME/luma/store` with a 128 MiB budget per source. Imports live under `$XDG_DATA_HOME/luma/store`.
- **Personalization → Login screen** previews three layouts, a picture, clock, avatar, power controls and colors. The installed Qt 6 SDDM theme stays inactive until an administrator approves **Apply login screen**. This changes the shared sign-in screen for all accounts and sessions. The activating user controls color and layout sync. Sharing an image takes **Apply picture**, which publishes a JPEG visible before login. To undo, choose **Restore previous theme**. The helper removes only Luma's managed override. From a text console an administrator can run `sudo /usr/local/lib/luma-0.10.3/bin/luma-login-theme restore`. The installer does not log anyone out or restart SDDM. This theme is for sign-in, separate from session locking.
- The default taskbar is now 48 logical pixels tall with 24-pixel icons. Existing custom sizes are retained. **Liquid glass** lives under **Colors & themes**.

For system accounts install AccountsService, polkit with a graphical agent, a supported terminal such as Kitty, and `passwd`. For sign-in customization use SDDM Qt 6 with local QML file reads enabled for its greeter (`QML_XHR_ALLOW_FILE_READ=1`). Install Qt 6 image formats for WebP. Store and online wallpaper downloads require Python 3, with Pillow for images, Qt 6 GIF support for animated previews and FFmpeg with the fd protocol for video stills. Install CAVA with PipeWire or PulseAudio for the spectrum. The media widget uses MPRIS. Test import checks and login rollback without administrator rights using `python3 -I scripts/test-luma-store.py` and `python3 -I scripts/test-login-theme.py`.

### Taskbar and motion

- Right-click an empty area of the bar and choose **Taskbar settings**. The six layouts are Classic, Floating, Windows, Finder, Islands and Tiles. Switching layouts preserves the Start logo, finish, colors, size and spacing. Older variations still work as custom configurations. Save a profile to reuse a combination.
- Drag **Taskbar size** to set the thickness from 44 to 84 logical pixels. Icons scale with it. Adjust **Icon size** afterwards for an independent size.
- In **Start logo**, choose Windows (default), Orb, Start label, Luma or a local picture. Use **Choose image…** for PNG, JPEG or WebP up to 8 MB and 4096 × 4096 pixels. Adjust **Logo size** and the color of applicable built-in symbols. Keep the image on disk. A missing picture falls back to Windows. Local profiles remember it, while portable exports omit the image and its path. On upgrade, known logo overrides from old presets revert to Windows once.
- Selecting Finder moves the bar to the top. Every other style places it at the bottom. After picking a style, use **Screen edge** to move the bar to any side. **Undo** restores the previous style and position together. Its menus control Luma and the active window without importing application menus. Drag pinned apps to reorder them. An app's context menu can split its windows independently.
- **Auto-hide** can react to maximized windows or overlap, stay on, or stay off. Move the pointer to the selected screen edge to reveal the bar. Adjust both delays and try **Reveal status area on hover** independently.
- **Window previews** controls hover, thumbnail size and layout, list mode, per-page limits, refresh rate and close buttons. A large thumbnail may scale a lower-resolution capture. **Alt + Tab** has its own settings for the carousel or grid, scale, transition and backdrop. Hold Alt and press Tab, use the arrows or wheel, then release Alt. Esc cancels.
- **Motion & pointer** offers individual window transitions, pointer blur and afterimages, smooth scrolling in Luma, and selection fade. **Show desktop files** is optional and shows up to 512 items from the XDG desktop folder. The motion trail is disabled in fullscreen. **Windows & motion** controls the Luma frame border. Client-drawn borders remain under application control.
- **File Explorer** has separate options for item selection, the navigation highlight, disk usage and preview colors. Only supported plain text is previewed, up to 12 KiB.

### Device and account controls

- **Network**, **Bluetooth** and **Sound** provide device controls and current status. Select a Wi-Fi adapter for scans. Expand an adapter to inspect its addresses. Choose inputs, outputs, mic level and application levels where PipeWire exposes the corresponding controls.
- **Displays** reads modes from the native Luma compositor. Preview the resolution, refresh rate and scale of one output. Confirm within 15 seconds or the compositor requests the previous settings again. Saved presets load on request. A nested test session uses the host display settings.
- **Apps** searches launchers and changes supported file and link associations after **Apply**. Search **Default apps** by file extension, MIME type or handler. Browser selection covers HTTP and HTTPS. Changes go to the Luma-specific `~/.config/luma-mimeapps.list` and leave global associations intact.
- **Accounts** edits the Start display name and avatar. **Privacy** controls the Start identity, clipboard collection and previews. Pausing history stops new entries and leaves existing ones available to clear. Session preferences live in a separate local file at `~/.config/luma/session.ini` and stay out of exported profiles.
- **Notifications** provides Do not disturb, banner options and a test message. **System** shows live memory and home disk usage, power profiles where supported and a copyable summary.

### Quick settings

Click the taskbar network and sound group or press **Super+A**. Drag a tile directly to save its new position. Release outside the grid to cancel. The pencil opens an editor for order and visibility. Use **Done** to save the layout with your other personalization settings. **Esc** or **Alt+Left** goes back, and **Esc** on the main panel closes it. Real device controls can affect the host even in a nested desktop.

- Use the icon to switch Wi-Fi, Bluetooth or Energy saver. Use the adjacent arrow to choose a network, manage devices or select a power mode. The taskbar shows Ethernet when wired. With no system battery the footer shows the connection instead.
- Wi-Fi uses NetworkManager over D-Bus. Open the list for a new scan. Select a saved network or enter a personal network password and choose whether to connect automatically. For new enterprise or legacy networks use the external connection manager. Bluetooth uses BlueZ. For new devices, use the discovery button. Pairing that needs consent or a PIN requires a Bluetooth pairing agent.
- The brightness control uses `brightnessctl` for a built-in backlight. On a desktop it can use `ddcutil` with the first supported active display. Enable DDC/CI on the display and ensure your user can access it. Hover or drag to see a percentage.
- Master volume and mute use `wpctl`. The mixer button opens the output selector, microphone mute and application volumes. Device switching and application streams need `pactl` and a PulseAudio-compatible server. The microphone uses `pactl` when the default WirePlumber input is missing. Power modes require `powerprofilesctl`, and airplane mode requires `rfkill` with write permission.
- Accessibility controls contrast, animations, shaded backgrounds and text size. Do not disturb silences Luma notification banners. The gear opens Settings. Right-click a tile for related settings and tools.

### File picker for Telegram and other apps

The session installer registers Luma's file chooser for the Luma desktop. Applications that use the XDG FileChooser portal, including Telegram Desktop on Flatpak, can open files, select folders and choose save locations in Luma. The system portal still manages access to the selected files. Other desktops keep their own portal preferences. Apps with built-in dialogs may look different.

In Telegram, use the attachment button and choose **File**. When Telegram suggests its internal profile or `tdata` directory, Luma starts in Downloads if available. Use **Ctrl** or **Shift** to select multiple files and **Esc** to cancel.

To test the staged chooser on an isolated session bus, install `dbus-run-session`, dbus-python and PyGObject and run `python3 scripts/test-file-portal.py build-session/stage`.

### Personalization

**Upgrading from 0.7 through 0.10.2** is automatic on first use. The 0.10.3 session reads your existing `~/.config/luma/appearance.json` and uses defaults for new options. If you set `XDG_CONFIG_HOME`, look in its `luma` directory instead. Sessions under the same account share this file. Save a local profile before experimenting if you want to return to your current setup.

Open **Settings → Personalization** with **Super+I** or through Start. Use **Ctrl+F** to find a setting and **Alt+Left** to return to the overview. Changes take effect in open Luma windows and panels. **Reset** inside a category restores just that category. **Reset all** on the overview restores the defaults and keeps saved profiles. Confirm either reset when prompted. **Undo** on the overview can reverse up to 32 changes in the current Settings session, including resets and applied profiles.

| Category | What you can change |
| --- | --- |
| Colors & themes · Background | Choose one of eight dark palettes, set the accent and override folder, window, menu and taskbar colors. Reset the folder color to follow the accent again. Use a picture, solid color or gradient. |
| Windows & motion | Pick the style and side of title buttons, adjust borders, opacity, corners and animation speed, or enable focus on hover and edge snapping. Apps that draw their own title bars control their own buttons. |
| Taskbar · Start menu · Clock & tray | Move the bar to any of the four edges, adjust icon spacing and preview delay, choose which controls to show, set the clock format and choose the Start layout. |
| File Explorer | Adjust scroll speed, icon size, row height and sidebar width. Choose single or double click, selection checkboxes, file extensions, thumbnails and default panes. |
| Notifications | Set banner position, count and default duration. Hiding message previews in banners leaves the messages available in Notification Center. |

**Fonts & text** lets you choose an installed interface font and adjust text size. Use **Import fonts** for local TTF or OTF files you have permission to use. Your fonts stay in your user data directory. Reopen applications after importing. By default Luma prefers Segoe UI for the interface, then [Selawik](https://github.com/microsoft/Selawik/releases), Inter and the system default. The monospace preference starts with [Cascadia Mono](https://github.com/microsoft/cascadia-code/releases) and Consolas. Persian text falls back to a font with the required glyphs. The session's Fontconfig rules apply only to applications launched through Luma. Applications can use their own typefaces.

#### Keyboard shortcuts

In **Keyboard shortcuts**, select one of 16 built-in actions and choose a letter for **Super** (the Windows key). **Clear** releases the letter. If another action uses it, confirm **Move** or **Swap**. Each letter can have only one owner. The same physical keys work with English and Persian layouts.

**Super+Z** opens Snap Layouts. Importing an older Z mapping unassigns that letter while preserving the other shortcuts. **Super+S** always opens Start, so you can still reach Settings after changing **Super+I**. The shortcuts shown beneath actions stay available, including **Super+Enter**, **Super+Shift+S** and **Alt+F4**. Neither the editor nor imported profiles can assign shell commands or replace power-menu and virtual-console shortcuts.

#### Profiles

Try [Tide Gold](examples/Tide-Gold.luma.json) with **Import…** for a top taskbar, traffic light buttons on the left, gold folders and a blue gradient. This example leaves your shortcut assignments and fonts intact. **Undo** restores the previous settings.

1. Under **Profiles**, enter a name and click **Save**. Names can contain up to 60 characters. Use letters, numbers, hyphens, underscores, internal spaces and internal dots. Persian names work. **Apply** restores a saved setup. **Replace** and **Delete** require confirmation. Undo cannot recover a deleted or overwritten profile.
2. Local profiles in `~/.config/luma/appearance-profiles.json` remember the desktop picture by path. Keep that image in place. To transfer your current settings, click **Export current**. Luma writes a new `.luma.json` file in **Documents → Luma Themes** and shows the path. Repeated exports get numbered filenames.
3. On the other computer, choose **Import…**. Settings apply immediately, including shortcut assignments and background mode. The local picture path stays intact. Exports omit that path, the image itself and font files. Use **Save** after importing to keep a named local copy.

Import accepts local, regular Luma theme files up to 64 KiB in version 1 of the `luma-appearance` format. It rejects symbolic links, unknown options, invalid values and embedded wallpaper paths. Use the exported file for transfer. The two configuration files above are for local storage.

### Clipboard history

Press **Super+V** or right-click the desktop and choose **Clipboard history**. Search previews and choose an entry with a click or Enter. Use **Ctrl+P** to pin, **Shift+F10** for the item menu, and **Esc** to dismiss. The original window receives a paste if it still has focus. In supported terminals, select an item and use the terminal's own paste shortcut. Restoring files always copies, even after a cut.

The shell keeps up to 25 entries, including up to 10 pins, in memory for the current login. The payload budget is 32 MiB with limits of 16 MiB for PNG and 1 MiB for text or file lists. History ignores primary selection and offers marked sensitive. Unmarked secrets may still appear. Use **Pause** before copying sensitive information. **Clear unpinned** preserves pins and **Clear all** removes them after confirmation. Clearing history leaves the current clipboard available.

### Context menus

Right-click the desktop, Start button, taskbar, tray controls or clock for shortcuts specific to that area. Right-click a Luma title bar for window controls. Native applications can provide their own title bars and menus. Text fields offer editing commands. In Files, right-click a tab, folder, sidebar location, breadcrumb, column header or empty space. Press **Shift+F10** for keyboard access. Right-click an image in Photos to copy it, reveal it in Files or set a wallpaper.

![Files context menu and font settings](docs/context.jpg)

### Desktop integration in 0.6.4

The file and directory pickers in Settings, Files and Photos follow the Luma theme. Use **Ctrl+L** to enter a path, **Ctrl+F** to search and **Ctrl+H** to show hidden entries. In the font picker, use Ctrl or Shift to select multiple files. Accent changes update the Luma folder artwork, taskbar and Start shortcuts without a restart. Applications with their own logos, file-type colors and custom file dialogs can keep their own styling.

Hover over an app to preview its windows. Click a preview to focus or restore it. The × closes that window. A minimized app can show a placeholder if it has released its image. The compositor renders from each window separately and sends thumbnails to the shell through a private socket. Luma keeps these frames in memory for the visible cards. Tabs inside a browser window remain under the browser’s control.

Open the tray with the up arrow or **Super+B**. Left-click an icon to activate the app and right-click to open its menu. The native shell hosts StatusNotifierItem icons and supports DBusMenu actions, including submenus. The program decides which actions it offers. Legacy XEmbed-only icons do not appear.

Open the notification center with the bell or **Super+N**. The native shell registers `org.freedesktop.Notifications` on the user bus. Popups appear above the taskbar and support actions provided by the sender. Up to 40 recent notifications stay in memory during a session. **Do not disturb** in the center and **Focus** in Settings and Quick Settings share the preference in `~/.config/luma/notifications.ini`. This suppresses Luma banners. Individual apps control their own sounds. If another server holds the notification name, Luma waits for it to become available. Nested test sessions leave the host desktop's tray and notifications alone.

### Start and taskbar

Tap **Super** to open Start. Type to filter applications and folders or choose **All apps**. Right-click a program to pin it, unpin it or move a pinned shortcut to the front. Keyboard users can press **Shift+F10** for this menu or **Ctrl+P** to toggle a pin. Pins persist in `~/.config/luma/start.ini`. Recommended shows available folders without tracking file activity.

The taskbar shows windows on the current desktop, including minimized windows. Click a single running app to minimize or restore it. Click a group to select a window by its preview. Right-click a task for Close window, Close all windows or New window when available. Pin or unpin a registered application here or from Start. Taskbar pins are independent of Start and persist in `~/.config/luma/taskbar.ini`. Windows without a corresponding launcher can still be closed. Middle-click to launch another instance where supported. Click the clock for a calendar or the end of the bar to show or restore the desktop.

![Taskbar context menu](docs/taskbar.jpg)

Hold **Alt**, press **Tab** to move through live previews, and release **Alt** to focus the selection. **Shift+Tab** moves backward, **Esc** cancels, and arrow keys or a mouse click select a window. Drag the title bar toward the left or right edge to split the screen, or to the top to maximize. Double-click the title bar to maximize or restore.

In Kitty and other windows with a Luma frame, place the pointer on an edge or corner until the resize arrow appears. Drag with the left button. The opposite edge stays fixed even when a terminal rounds dimensions to character cells. Restore a maximized window first with **Super+Down** or a double-click on its title bar.

Open **Task View** from the taskbar or press **Super+Tab**. Click one of four desktop cards or press 1–4. Down moves keyboard focus to the desktop strip. **Super+Ctrl+Left/Right** selects a neighboring desktop. Each desktop separately remembers which windows Show Desktop should restore.

![Task View with four virtual desktops](docs/task-view.jpg)

### Files

Open **View** to select a layout. **Ctrl+Shift+1** through **8** select extra large, large, medium, small, list, details, tiles and content. **Ctrl+Shift+0** restores the mixed folders and details layout. Use Ctrl+wheel to zoom. Click column headers or use **Sort** to sort by name, modification time, type or size. View, sort order and hidden items are saved in `~/.config/luma/files.ini`. Compact rows, navigation and preview panes are per-window controls.

**Alt+P** toggles the preview pane. **Alt+Enter** opens properties for the selection. **Ctrl+Shift+N** creates a folder and **Ctrl+Shift+F** starts a blank text document. Use **Ctrl+L** or **Alt+D** to edit the address.

Drag on empty space to draw a selection rectangle. Use Ctrl to select individual items or Shift to select a range. Drag selected items onto a folder, a breadcrumb, a sidebar location or another tab. Within one Files window, dragging on the same filesystem moves items and **Ctrl** copies. A drop into another Files process or across filesystems copies and keeps the original. Existing names are protected against replacement. A copy to the same folder gets a new name.

Use **Ctrl+X**, **Ctrl+C** and **Ctrl+V** to cut, copy and paste. Cutting moves only when pasted in the originating Files process. **F2** renames, and **Delete** asks before sending files to Trash. The context menu supports the same operations. A middle click opens a folder in another tab.

![File manager View menu](docs/view.jpg)

### Archives and file actions in 0.6.3

Select one ZIP, 7z, RAR or tar archive. Right-click **Extract all…** or press **Ctrl+Shift+E** to choose a destination and whether to open it afterwards. **Extract here** places the contents next to the archive. **Extract to “name”** creates a sibling folder. The toolbar shows **Extract all** when applicable. Compressed tar support depends on the filters built into libarchive.

Select files or folders and press **Ctrl+Shift+Z** or choose **Compress to ZIP…**. Files suggests a name and lets you change the output path. Existing top-level names get a number on collision. The archive worker supports cancellation and prompts for passwords on supported encrypted ZIPs. Extraction rejects unsafe paths, links and special files. Limits are 100,000 entries and 64 GiB of expanded data.

Use **Open with…** for a one-time choice of app. Right-click an image to set the desktop background or select TTF or OTF files to install fonts for your account. The transfer submenu can copy or move a selection to another folder, duplicate it or create a symbolic link to one item.

### Fullscreen games in 0.10.3

Luma honors the initial X11 fullscreen flag and treats borderless, fixed-size game windows matching a monitor as fullscreen. The taskbar cannot receive clicks through a fullscreen surface. Alt+Tab to a normal window restores the desktop, and switching back restores the full output. Resizable maximized windows still use the desktop work area.

### Sharing a screen or window in 0.9.6

Start a screen share in Firefox or another ScreenCast portal client. Allow the request in your browser, select a screen or application window in the Luma dialog, check the still preview and press **Share**. Press Escape to cancel. The red taskbar timer or Super+Shift+S ends the stream. Each new session needs a new selection. The portal sends one video source at a time, up to 20 fps, without audio or the pointer. Window capture uses the selected surface tree and excludes independent popups. Sharing and local video recording cannot run together.

The build needs libpipewire-0.3 headers. At runtime use PipeWire, a session manager such as WirePlumber, xdg-desktop-portal, python-dbus, python-gobject and GTK 3. Log into the 0.10.3 session to start its private broker. The broker uses the compositor's inherited socket. There is no public framebuffer socket.

### Screenshots and screen recording in 0.6.5

**Super+Shift+S** freezes the display under the pointer. Choose **Screenshot** (S, the default) or **Record** (R). For a screenshot, drag a rectangle in either direction. Releasing the mouse puts its PNG on the Wayland clipboard. Escape or right-click cancels and preserves the previous selection. The toolbar and **Ctrl+A** can also copy the entire display. The picker closes after two minutes.

A screenshot banner shows a thumbnail and **Save screenshot** for the current region, or **Open** and **Show in folder** for a saved image. Banners follow privacy and Do not disturb settings. Paste the image into a chat or editor with **Ctrl+V**. Pasting into a folder in Files creates a new private PNG. **Print Screen** simultaneously copies the entire display and tries to save it under `~/Pictures/Screenshots/`.

For video, select **Record**, drag a rectangle or choose **Full screen** (Ctrl+A), and press **Start** or Enter. Redraw the region to adjust it before starting. Stop using the red timer in the taskbar or press **Super+Shift+S** again. Luma writes a silent H.264 MP4 at 20 fps to `~/Videos/Recordings/`. The recording uses the selected output's scene without the hardware pointer. Odd dimensions are padded with black to the next even size. Switching away from the login session or losing the output ends capture. Wait for the save message before signing out.

Recording requires FFmpeg with the libx264 encoder. Screenshots work without FFmpeg. The compositor only accepts a recording request from its own picker and sends the selected rectangle to a background encoder. Recordings use private file permissions. The taskbar can stop a recording and cannot start one.

![Selecting a region of a frozen desktop](docs/snip.jpg)

### Terminal and power

- Version 0.3.2 fixes a compositor deadlock when a window and its title bar exceed the usable screen height. A terminal can keep its saved size and configuration. The taskbar, terminal shortcuts and Files use the same terminal selection. Set `LUMA_TERMINAL` to an executable name or path before starting Eclipse to override the default Luma Terminal selection.
- The power button is in the lower right of Start, opposite the user name. Select **Log out**, **Restart** or **Shut down**, then confirm. Press **Esc** to go back. Save your work before confirming. Restart and shutdown require a native Luma session and systemd permission. Nested sessions can end only their own Luma session.
- The volume, microphone mute and brightness keys use `wpctl` or `brightnessctl` on the native seat. Brightness needs a compatible backlight.

### Keyboard, Photos and window controls

- Click **ENG** or **فا** on the taskbar or press **Alt+Shift** or **Super+Space** to switch the keyboard between English (US) and Persian (Iran). The label reflects the actual keyboard group. This changes typed text, leaving the interface language unchanged.
- The Photos icon and the launcher open **Luma Photos**. Open a picture in Files or press **Ctrl+O** in Photos. Use the arrow keys to browse, double-click to zoom, **Ctrl+0** to fit and **Esc** to return to the gallery. Available formats depend on Qt image plugins. Other desktops retain their own file associations.
- Eclipse draws the minimize, maximize or restore, and close glyphs in the window frame. Firefox and other GTK 3 applications that use the desktop button layout get minimize, maximize and close on the right. Applications with custom controls may look different.

![Luma Photos showing a sample image with Persian input selected](docs/photos.jpg)

### App launching and folder integration in 0.6.2

On native login, Luma publishes the display names and desktop identity to the user bus. A nested preview leaves the host bus alone. Flatpak launchers use their exported Exec line through GIO. X11 clients use the session's Xwayland display when available. Set `LUMA_XWAYLAND=0` before launching the compositor to disable it.

Firefox **Show in Folder** sends a request to `org.freedesktop.FileManager1`. The native shell claims the service if available. Files opens the parent folder, selects the requested items and scrolls to the first match. Local paths and file URIs are supported. If the file has disappeared, Files opens its parent and displays a notice. On the first native login, Luma creates a desktop-specific `luma-mimeapps.list` in the user's XDG configuration directory if missing. The generic association and any pre-existing Luma preference stay intact.

GTK clients started in Luma use the bundled Eclipse title buttons. Set `LUMA_GTK_THEME=0` before login to keep the host theme. Apps drawing their own buttons may ignore GTK styling. The Firefox stylesheet provides rectangular controls, a red close highlight and separate maximize and restore icons. Firefox has an [optional caption stylesheet](desktop/firefox/luma-caption.css). The installer leaves browser profiles untouched. To opt in, copy the file into the profile's `chrome` directory, import it at the top of `userChrome.css` with `@import url("luma-caption.css");`, enable `toolkit.legacyUserProfileCustomizations.stylesheets` in `about:config` and restart Firefox. The choice affects that profile across desktops. Remove the import to undo it.

### Optional login session

After testing, review `scripts/install-session.sh` before using it for system-wide installation with sudo. Choose **Luma (Eclipse 0.10.3)** in SDDM for a separate login. The installer leaves the current session running and keeps all previous Luma entries if present. The new compositor starts at the next login to the new entry. Save your work before ending a session. To switch back, choose your usual desktop at the next login.

The session installer also installs a Luma-only default for the GTK title buttons if GLib and `gsettings-desktop-schemas` are available. For an existing installation run `scripts/test-gtk-layout.sh`, then `sudo scripts/install-gtk-layout.sh`. Fully quit and reopen Firefox for a cached layout to refresh. Explicit user preferences still take priority. The override in `/usr/share/glib-2.0/schemas/55-luma.gschema.override` applies only when the current desktop is Luma.

| Default shortcut | Action |
| --- | --- |
| Alt+Shift or Super+Space | Switch the input language |
| Super, Super+S or Super+R | Start and search |
| Super+A | Quick settings |
| Super+V | Open or close clipboard history |
| Super+D | Show or restore the desktop |
| Ctrl+N | Open the current folder in another Files window |
| Ctrl+T / Ctrl+W | New tab / close tab in Files |
| Ctrl+Tab / Ctrl+Shift+Tab | Next tab / previous tab in Files |
| Super+E / Super+I | Open Files / Settings |
| Super+Enter or Ctrl+Alt+T | Open a terminal |
| Super+B | Show hidden tray icons |
| Super+N | Show the notification center |
| Super+Shift+S | Screenshot or recording picker, stop a running recording |
| Print Screen | Copy and save the full display under the pointer |
| Alt+P / Alt+Enter | Preview pane / file properties |
| Super+Ctrl+Left or Right | Switch to an adjacent desktop |
| Super+1 through Super+4 | Switch workspace |
| Super+Z | Show snap layouts |
| Super+Left / Super+Right | Snap left / snap right |
| Super+Up / Super+Down | Maximize / restore or minimize |
| Super+M / Alt+Tab | Minimize / switch with previews |
| Super+Tab or Ctrl+Alt+Tab | Open Task View. Esc cancels. |
| Super+Q or Alt+F4 | Close the active window |
| Ctrl+Alt+Delete, Super+Esc, Super+Shift+Esc or Super+Shift+E | Open or dismiss the power menu |

The [compositor](compositor/) is derived from Smithay’s [Anvil](https://github.com/Smithay/smithay/tree/v0.7.0/anvil) example. See the [upstream MIT notice](compositor/LICENSE.smithay).

## Luma Studio 0.2

Studio is an optional layout editor and Hyprland utility. Its preview settings apply to Studio. Eclipse has its own shell and window management.

| Page | Shortcut | What changes |
| --- | --- | --- |
| Studio | Ctrl+1 | Preview the Classic (F1), Floating (F2) or Tiling (F3) layout |
| Windows | Ctrl+2 | Act on a specific, explicitly selected Hyprland window |
| Plugins | Ctrl+3 | Enable panel widgets and preview their output |

The file browser, appearance window and Wi-Fi controls in Studio are samples. **F1–F3 and `--plan` only affect the preview or calculated geometry.** Other sessions, including KWin, can use Studio without live window control.

### Build Studio

Use Linux, a C++20 compiler, CMake 3.21+, Ninja, Qt 6.5+ with Qt Quick Controls and SVG, and toml++. Tests also use Python 3. On Arch Linux the relevant packages are `gcc`, `cmake`, `ninja`, `qt6-base`, `qt6-declarative`, `qt6-svg`, `qt6-wayland`, `tomlplusplus` and `python`. The [Linux workflow](.github/workflows/ci.yml) lists the Debian 13 packages for a headless Studio build.

From the repository root, run the following commands.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/luma
```

For an optional per-user install, run `cmake --install build`. Open **Luma Studio** from the application menu or run `"$HOME/.local/bin/luma"`. Set the prefix at configure time so the launcher points to the correct binary and icon.

### Preview with a separate Studio configuration

This example works without a running compositor. It writes only to the build directory.

```sh
./build/luma --config build/demo.toml --set layout=tiling --set gap=18 --set dock=false
./build/luma --config build/demo.toml --check
./build/luma --config build/demo.toml --plan 1920x1080
./build/luma --config build/demo.toml --render build/tiling.png
./build/luma --config build/demo.toml --render-page windows --render build/windows.png
./build/luma --config build/demo.toml --render-page plugins --render build/plugins.png
```

`--plan` returns `x`, `y`, `w` and `h` in logical pixels for the usable area, panel, dock, files, settings and network surfaces. Valid dimensions range from 480×320 to 32768×32768. The renderer captures the Studio window at its own size. It uses Qt's offscreen platform and software renderer.

### Control a Hyprland window

Live actions target **Hyprland 0.57.2 with Lua support** and use its local command socket. Open **Windows**, choose a window and select **Focus**, **Float** or **Return to tiling**. **Left**, **Right**, **Center** and **Fill** put that window in floating mode and position it within the monitor's available work area using the configured `gap`. Hyprland may reflow the remaining tiles. Luma never applies a layout automatically.

**Undo** in Studio restores one previous placement. Hyprland may assign a different tile when returning to tiling. The CLI has no undo history.

These shortcuts work only on the Windows page while Luma has keyboard focus. Select a row first to enable placement commands.

| Shortcut | Action |
| --- | --- |
| Ctrl+Left / Ctrl+Right | Snap to the left / right half |
| Ctrl+Up / Ctrl+Down | Fill the work area / center |
| Ctrl+F / Ctrl+T | Float / return to tiling |
| Ctrl+Enter | Focus the selected window |
| Ctrl+Z / F5 | Undo one placement / refresh the list |

The list refreshes on relevant Hyprland events. Use F5 after manual moves or resizes. Fullscreen, pinned, grouped and special-workspace windows support focus only.

Run `./build/luma --windows` to list available windows. The JSON object contains a `windows` array with a `key`, `app` and placement details per entry. Luma omits window titles. Copy the selected key into the following command in place of `KEY`. Running it moves the real window.

```sh
./build/luma --window 'KEY' --action left
```

Valid actions are `left`, `right`, `center`, `fill`, `focus`, `tile` and `float`.

### Panel plugins

Open **Plugins** to preview and toggle the bundled widgets. They start disabled. You can also manage them from the CLI.

```sh
./build/luma --plugins
./build/luma --enable-plugin desk-stats
./build/luma --disable-plugin desk-stats
```

Local widgets are declarative JSON files in the `plugins/` directory beside the active TOML file. Luma stores enabled IDs in `plugins-state.json` in that same configuration directory. See the [widget format and recovery guide](docs/plugins.md) for a working example and supported placeholders.

### Studio settings and recovery

By default Studio creates `$XDG_CONFIG_HOME/luma/config.toml`, usually `~/.config/luma/config.toml`. To experiment with a different file, pass `--config PATH` to each invocation. Start from [the complete example](config/default.toml). Version 1 requires every field below and rejects unknown keys.

| Key | Default | Accepted values |
| --- | --- | --- |
| `version` | `1` | Integer schema version |
| `layout` | `"floating"` | `classic`, `floating`, `tiling` |
| `gap` | `12` | 0–32 logical pixels |
| `radius` | `14` | 0–28 logical pixels |
| `accent` | `"#276EF1"` | Six hexadecimal digits after a hash |
| `animations` | `true` | Boolean |
| `duration` | `220` | 0–600 milliseconds |
| `panel`, `dock` | `true` | Independent visibility flags |
| `widget` | `"workspaces"` | `workspaces`, `clock`, `system` |

In Studio, use **Ctrl+O** to open the configuration file and **Ctrl+R** to reload it manually. Studio watches the file and its directory so editors can replace the file atomically. A malformed edit leaves the previous valid layout on screen and the invalid file available for repair. On startup, a valid adjacent `.last-good` copy can recover the preview if the current file is malformed. Fix the errors in the file, then save it. **`--reset` overwrites the selected file with the defaults.** Back up any edits you want to keep first.

Use `--check` to validate an existing file without writes and `--show` to inspect its JSON values. Repeating `--set` applies a group of changes together. Writes use a canonical format and discard comments. Use regular files of at most 64 KiB. Luma rejects symlinked config files.

### Widget integration

Run `./build/luma --runtime-json` to inspect the active session without opening a configuration. Run `./build/luma --watch` for newline-delimited JSON. Each record includes `runtime`, `values`, `error`, `pluginError` and a `plugins` array. Each enabled widget supplies `id`, `name` and rendered `text`. Consumers should check `runtime.connected` because the first record can precede the asynchronous Hyprland query. A workspace ID of zero can indicate a named workspace or preview mode. Runtime snapshots omit application names and window titles.

#### Quickshell

With Quickshell installed, launch the [sample indicator](widgets/Workspace.qml) from the repository root.

```sh
PATH="$PWD/build:$PATH" qs -p "$PWD/widgets/Workspace.qml"
```

The indicator shows enabled plugins when present. Otherwise it follows the configured panel widget and workspace events. Click the indicator to close it. To connect another shell, consume the JSON stream in that shell's own widget API.
Use a Quickshell package built against your installed Qt version. The sample is optional and never added to autostart.

#### Waybar

Ensure `luma` is on Waybar's PATH. Merge the [sample configuration](widgets/waybar.jsonc) into your existing bar and add `custom/luma` to a visible module list. The command `luma --waybar` runs continuously and emits one JSON object per update.

These examples run in their respective hosts. They do not load compositor plug-ins into Luma.

## Development

See [CONTRIBUTING.md](CONTRIBUTING.md) for the code map, test procedure and review checklist.
