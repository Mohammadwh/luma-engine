# Luma Eclipse

## Why I built Luma

I wanted people moving from Windows to Linux to feel at home on their first day. Luma keeps everyday tasks familiar, from launching apps and browsing files to switching between windows.

## Installation

Start with a working Arch Linux x86_64 installation, an internet connection, graphics drivers and a regular account with sudo access. On NVIDIA, enable DRM modesetting first.

The installer updates the system and may enable SDDM, Bluetooth and NetworkManager.

### Prebuilt Arch release

Download and verify the [0.17.0 release](https://github.com/Mohammadwh/luma-engine/releases/tag/v0.17.0) with curl, tar and zstd. The installer prompts before updating packages. After successful installation reboot and select **Luma (Eclipse 0.17.0)**.

```bash
(
  set -e
  mkdir -p "$HOME/luma-install-0.17.0"
  cd "$HOME/luma-install-0.17.0"
  url=https://github.com/Mohammadwh/luma-engine/releases/download/v0.17.0
  pkg=luma-0.17.0-arch-x86_64
  curl -fL --retry 3 -o "$pkg.tar.zst" "$url/$pkg.tar.zst"
  curl -fL --retry 3 -o SHA256SUMS "$url/SHA256SUMS"
  sha256sum -c SHA256SUMS
  tar -xf "$pkg.tar.zst"
  cd "$pkg"
  sudo bash install.sh
)
```

### Build from source

```bash
# For a first installation from GitHub
sudo pacman -Syu --needed git
git clone https://github.com/Mohammadwh/luma-engine.git
cd luma-engine
# For a local archive or repeat installation, run this from the project directory
bash scripts/install-arch.sh
```

Reboot and select **Luma (Eclipse 0.17.0)** on the sign-in screen.

The build log is in build-session/install-*.log. Use LUMA_JOBS=1 on low-memory machines. Repeat installation backs up the matching session under /usr/local/lib/.luma-backup.*. Custom greeter files and other display managers are preserved. Use a working graphics driver with DRM/KMS and enable 3D acceleration in a VM.

On a fresh system the installer selects the bundled Luma greeter for the first boot. Upgrades leave the selected theme, image and user profile unchanged. To opt in on an older installation with no local SDDM theme selection, run `sudo /usr/local/lib/luma-0.17.0/bin/luma-login-theme install-default`. This does not reset an existing profile.

Select **Settings → Personalization → Login screen** to preview **Eclipse Night** (left), **Blue Bloom** (centered) or **Sunrise** (right). Choose **Apply login screen** to publish the design to the shared SDDM sign-in screen. The same design is available to the profile owner on session lock. Choosing a custom image switches back to the regular design.

### If the session returns to sign-in

Check `~/.local/share/sddm/wayland-session.log` and `sudo journalctl -b -u sddm` before retrying. If the primary GPU has no usable renderer, Luma switches to software mode automatically. To select it manually, try **Luma (Software)** in the session selector. This runs the desktop inside Weston using software rendering and still requires a working DRM/KMS display. It is slower and lacks native display configuration, screen sharing and some system controls. Choose **Luma (Eclipse 0.17.0)** to return to the native session.

## Luma Wallpaper

Open **Luma Wallpaper** in the launcher, choose **Open Luma Wallpaper** under **Settings → Personalization → Background**, or run `luma-desktop --wallpaper`.

- **Live Wallpaper → LivelyWallpaper.app** searches the [independent wallpaper library](https://livelywallpaper.app/live-wallpapers/). Click a cover for a muted preview. **Download** saves the full MP4 in **Saved**, with an HD fallback. No Steam account or client is needed.
- **Live Wallpaper → Steam Workshop → Browse Workshop** (or **Public browser** when Steam is set up) opens the [public Wallpaper Engine gallery](https://steamcommunity.com/workshop/browse/?appid=431960) inside Luma. In a narrow window, use the globe for the in-app gallery and the link icon for Steam. Choose an item or paste its public URL or ID. **Download original** checks Valve's public metadata for a direct original from a Steam CDN. Standalone MP4, WebM, PKG and HTML files are supported. The limit is 160 MiB, or 16 MiB for HTML. A public listing often has no direct file URL. Those items still need Steam's subscription and installation process. Luma never uses a preview as an original, asks for Steam credentials, or runs executables.
  - Installed Wallpaper Engine libraries on Linux, including Flatpak installations and extra library paths, are detected automatically. For a mounted drive, use **Choose folder…** and select a Steam library, `steamapps/workshop/content/431960` or a project folder. **Refresh** rescans it. **Auto-detect** clears a manual choice.
  - The local filter matches titles, authors and item IDs. Keep the library or project folder available. **Save** and **Set wallpaper** reference the installed files in place.
- **Live Wallpaper → Web & Scene** includes Tidal Glass, Ember Dunes, Moonlit Pines and Prism Tide. Use **Open project…** or drag in an HTML file, `project.json`, `scene.json` or a `.pkg` archive.
  - Web wallpapers run local HTML, CSS and JavaScript in a separate off-the-record Qt WebEngine profile. Keep a project in its own folder with its assets. Run only trusted projects. **Run preview** enables the current preview. **Set wallpaper** grants desktop playback locally. Changing the entry HTML requires approval again. Remote assets, extra windows and device permissions are blocked. Web projects can receive property defaults, pointer events, pause notifications and stereo spectrum callbacks.
  - Luma reads 2D scenes and package indexes directly. The native renderer supports image and text layers, common TEX textures, parallax and numeric keyframes. The offline WebGL 2 renderer supports custom GLSL shaders, multipass effects, OBJ, glTF, GLB and selected static MDL meshes. See the [scene guide](docs/wallpaper-scenes.md) for supported formats and limitations. A partial preview reports skipped layers or effects. Scenes that have no renderable layers cannot be applied.
  - Try **Prism Tide** or **Tidal Glass** and enable **React to system audio** to follow the default playback output. This shared option starts off. It uses no microphone.
  - Web and Scene playback pauses with Game Mode and when a fullscreen window covers the display. Web, Scene and local Workshop references are excluded from portable profile backups. Use media you have permission to use. No third-party gallery downloads are bundled.
- **Photo Wallpaper** opens a selected [HDQWalls](https://hdqwalls.com/) category in your browser. After you open the site, Luma watches Downloads for the next completed image for up to ten minutes. You can stop waiting, drag in a file or use **Open photo**. A download opens a preview only.
- **Set wallpaper** changes the shared background and stops the slideshow. Display-specific overrides remain in Settings. **Save** bookmarks the item in **Saved** and opens a sheet where you can select more collections or create one. Selecting an existing check mark removes just that reference.

Saved photos and direct downloads are kept in `$XDG_DATA_HOME/luma/wallpapers/library` (normally under `~/.local/share`). Settings and the app share collections. Slideshows skip videos. The background settings page keeps included and local media controls. Building requires Qt 6.8 or newer with WebEngine Quick, plus liblz4. The Arch package list includes both.

## Desktop widgets and animated backgrounds

Open **Settings → Personalization → Desktop widgets**. The ii, iRiS, Python and Desktop collections run inside Luma. They keep the previous layout IDs, so existing placements survive upgrades. The 131 entries use native Luma designs and shared components. No Ryoku installation, copied configuration or QuickShell process is needed for them. The separate QuickShell settings page still manages external scripts.

- Search for **Line Equalizer** to display the playback waveform. It uses the default output monitor. The other spectrum styles use CAVA.
- Choose a city or GitHub username and press **Enable** to request weather or public activity. Each computer needs its own approval. Personal paths and cities stay out of exported themes.
- Bluetooth charge and CPU temperature require hardware reporting those values. EasyEffects presets require local presets. Desktop cards display live information. Select a card in Desktop widgets to edit notes, manage tasks, open chat or mail, log water and control playback. Online calendars use a read-only HTTPS iCalendar subscription. See the [widget guide in Persian](docs/widget-services-fa.md).
- The Store opens with bundled designs offline. Third-party catalogs are optional and load only when selected. Legacy widget IDs remain for profile compatibility.

## Icon packs

Open **Settings → Personalization → Icon Pack** to preview and switch packs. The selection applies immediately to Luma controls, folders and built-in application icons. External applications keep their own icons.

- **Microsoft Fluent** is the default. Luma ships a subset of [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons) under the [MIT license](desktop/icons/fluent/LICENSE). See the [asset list](desktop/icons/fluent/SOURCES.txt) for upstream names and adaptations.
- **Luma Original** restores the original line drawings and artwork, including accent colors on the folder and planet.
- **Custom Icon Pack** imports a local folder. Use lowercase names such as `folder.svg`, `gear.png`, `search.svg`, `volume-2.png` and `bell.svg`. See [supported names](desktop/IconNames.h). The same name applies to both controls and app artwork where they overlap. PNG takes priority over SVG. Missing icons use Fluent.

Imports accept static, self-contained SVGs up to 128 KiB and PNGs up to 2 MiB, with a maximum input size of 2048 × 2048 pixels and a 24 MiB total read limit. Luma saves copies up to 256 × 256 pixels under `$XDG_DATA_HOME/luma/icon-packs` (normally `~/.local/share/luma/icon-packs`). Reimport after editing the source folder. Local profiles and Undo can recall imported packs. Exported profiles use Fluent for custom packs, so import the folder separately on another machine.

## Desktop controls in 0.17.0

- **Settings → Apps → Installed apps** shows **Uninstall** for managed Arch packages and Flatpak apps. Check the package name and installation scope before confirming. Progress follows transaction stages. Built-in components and unmanaged launchers are protected.
- To install a new version from a local build without refreshing a running shell, use `sudo scripts/install-session.sh build-session/stage --upgrade --defer-shell-refresh`. Run the activation command printed by the installer when ready. Sign in to the new session for the compositor changes.
- **Settings → Personalization → Taskbar** offers Windows 11 Light and Dark alongside the six earlier layouts. New profiles start with the light taskbar. Applying a Windows 11 layout centers the controls on a 48 px bar and preserves auto-hide, tray order and pinned apps. Use **Taskbar appearance** to change the colors independently.
- **Personalization → Colors & themes** includes Windows 11 Light and Dark. Custom window, menu and taskbar colors support light backgrounds.
- **Personalization → Background → Windows 11** includes six original still images in Bloom and Captured Motion. Glow, Sunrise and Flow offer twelve silent, 12-second loops at 1080p and 24 fps. Hover over a video to preview it. Select a tile to apply it to the chosen display. Blue Bloom and the other Luma Motion backgrounds remain animated.
- The [Windows 11 image catalog](https://github.com/bartekl1/windows-ui-assets/blob/main/Tables/Windows%2011%20Wallpapers.md) identifies the source images. To rebuild the clips offline from local copies, run `bash scripts/make-win-motion.sh INPUT_DIR` with `img20.jpg` through `img23.jpg` and `img28.jpg` through `img35.jpg`. The unmodified stills use images 0, 19 and 24 through 27. Rendering uses C++17, OpenMP, FFmpeg and ImageMagick. Playback uses the bundled MP4 and WebP files.

- **Settings → Personalization → Taskbar → Tray style** offers Fluent + Minimal (default), Fluent, Minimal and Glass. Drag the arrow, language, network, speaker, battery, clock or bell along any screen edge. Release outside the status area to cancel. Hidden devices keep their place. **Reset tray order** restores only the sequence.
- Quick Settings opens from network, sound or battery. Right-click each for its own menu. New notification banners briefly tilt the bell, respecting Do Not Disturb, Game Mode and disabled animations.
- **Win+Z** offers ten layouts. Press a digit again to cycle through its zones. Press **Space** or **Shift+Enter** to fill the other zones with Snap Assist. **Space** then skips a zone and **Esc** ends the sequence.
- **System → Game Mode** reduces background activity, glass, motion and ordinary notification banners. Automatic mode responds to any fullscreen application. The Quick Settings tile is optional.
- **System → Diagnostics & crash history** runs local checks. Review the last 64 incidents and explicitly choose a folder to save a private JSON report.
- **Terminal** offers twelve text logos rendered by Fastfetch with full and compact variants. Custom images remain supported.
- **Personalization → Motion & pointer** includes Lift and Focus. In **Windows & motion**, opt into application-specific controls for GTK and Firefox or request native frames for Code editors. Changes to those app profiles carry across sessions and desktops.

### Files, screen text and workspaces

- **Quick access** puts pinned folders above This PC. Use the pin beside a shortcut to add or remove a favorite. Large folder icons can display a sample image or document. Disable thumbnails to hide folder previews or disable text previews to omit excerpts.
- Active controls adapt to the desktop palette. Blue controls use white labels and symbols in the Windows 11 Light theme. The authorization prompt follows appearance changes while open.

- **Luma Peek** opens the selected item in Files with **Space**. Use the arrow keys to browse and **Esc** to close. Peek supports local images, text, folder listings, the first PDF page and a video frame. **Ctrl+Space** toggles selection.
- **Luma Drop** opens from Files with **Ctrl+Shift+D** or **Drop**. Add up to 256 local items across folders. Drag the group to an app or choose **Copy all to…**. Closing the shelf clears its list and leaves the originals in place.
- **Luma Lens** starts from **Win+Shift+S**, then **T**. Select a region or use **Ctrl+A**. Edit the result and press **Ctrl+Enter** to copy. Tesseract reads Persian and English offline with the `fas` and `eng` models. Lens keeps the image in memory.
- Right-click the desktop or taskbar and open **Workspace profiles** to save a named arrangement. Restore moves matching windows and can reopen known apps. Profiles contain app IDs, desktops, display names and geometry. Reopen documents and browser tabs in the apps themselves. Fullscreen windows stay in place.

### Input, privacy and notifications

- **Settings → Languages → Smart Language** remembers a layout per app until sign-out. Changing the configured layouts clears that memory.
- Select text mistyped on the Persian or US keyboard and press **Win+Ctrl+K**. The result replaces the clipboard. Automatic paste needs an app that supports primary selection and stays focused. For manual correction, copy the text and right-click it in **Win+V → Fix layout and paste**. Text containing both scripts is skipped.
- The **privacy indicator** lists microphone and camera users detected through PipeWire and visible processes with open V4L2 devices. Click it to open **Settings → Privacy**. The indicator does not record audio or video. Direct device access may be invisible to the current user.
- Open **Background apps → Pin**, select tray icons and choose **Done**, or drag an icon onto the taskbar. **Shift+right-click** removes a pin. Pins return when their apps start again.
- Use the clock on a notification to **Snooze** for 5 or 15 minutes, 1 hour or 4 hours. **Snoozed → Show now** brings it back early. Pending reminders are cleared at sign-out.

## Session and launcher essentials

- The launcher watches application entries for installs and removals. Use **Refresh** to rescan manually.
- In **Settings → Network**, control Ethernet and Wi-Fi adapters individually and rescan nearby wireless networks.
- **Eclipse Night** and **Blue Bloom** include motion backgrounds. **Sunrise** can refresh its daily image from Microsoft Spotlight, with Bing and local fallbacks.

### Settings → Updates

- **Update Luma** checks the latest stable GitHub release independently of Arch repositories. Review the version, choose **Install** and authorize the installation. Luma verifies the download, installs any missing dependencies and checks the new session before reporting success. **Cancel** leaves the installation unchanged. This manual action works during a pause and keeps your schedule.

- **Check for updates** checks the desktop and Arch repositories together. **View packages** shows download sizes and versions. After confirmation, **Update all** downloads packages of 10 MiB or more individually, then smaller packages in parallel. It verifies the plan before a single full Arch upgrade, then checks for a new Luma release. AUR helpers are outside this workflow.
- **Install updates automatically** is off by default. Choose Luma, Arch packages, or both. Set a local time and a daily or weekly schedule, then save with administrator approval. A persistent systemd timer runs even when Settings is closed. A missed run can start after boot. Package upgrades may require manual intervention. Luma never reboots automatically.
- Pause background checks and installations for 1 or 4 hours, 1 day, 1 week or 30 days. Resume early at any time. Manual actions stay available. Pausing leaves an ongoing transaction alone. The separate daily check switch only controls notifications for the current user.
- Stable Luma downloads are checked against the SHA-256 in GitHub release metadata. Use **Restart shell** to reload the desktop while keeping apps open. This clears temporary notifications and clipboard history. **Start → Power → Restart compositor** requires closing apps first. Sign out and back in if your current session does not support restarting the compositor. **Roll back** restores the previous desktop selection and switches automatic installation off. Installed packages and personal files stay in place.
- **Settings → System** still provides service status, diagnostics and crash history. For a failed unattended run, check the last result in Updates or `journalctl -u luma-auto-update.service`.

### Desktop and system

- The lock and greeter use Luma's own login face. Activating the Luma sign-in theme on a system with a Ryoku session wrapper selects the stock SDDM launcher and X11 greeter. The desktop itself stays on Wayland. Restore undoes the managed override.
- Select a monitor before changing its wallpaper or brightness. External monitors must expose DDC/CI and a usable I²C bus. For fullscreen content, video playback and unnecessary widget updates pause on the covered output.
- **Personalization → Profiles** can save or restore a private, unencrypted `.luma-profile` file. Keep it private. It includes local widget content and supported media up to 512 MiB. Apps, passwords and online permissions do not transfer.
- **Win+.** opens symbols, **Win+H** opens local dictation, **Win+U** opens accessibility options. Dictation downloads the multilingual Whisper Tiny model once with permission. **Win+Ctrl+D** adds a desktop up to nine. **Win+Ctrl+F4** moves windows before removing a desktop.

## Test after reboot

- Open Settings → Languages, add German, change the order and apply. Try Alt+Shift, Super+Space and the taskbar indicator. Remove a layout and sign in again to check persistence.
- Open Settings → Personalization → Login, choose a style and local image, then apply. Authorize the change. Sign out to verify the SDDM greeter. This applies to all accounts and is separate from locking a running desktop.
- For startup problems, inspect journalctl -b -u sddm and ~/.local/share/sddm/wayland-session.log.

## Screenshots

![Luma desktop with the taskbar menu open](docs/taskbar.jpg)

| File manager | Task View |
| --- | --- |
| ![View options in Files](docs/view.jpg) | ![Four virtual desktops in Task View](docs/task-view.jpg) |
| **Photos** | **Screenshot tool** |
| ![An image open in Luma Photos](docs/photos.jpg) | ![Selecting an area of the desktop to capture](docs/snip.jpg) |
