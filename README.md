# Luma Eclipse

## Why I built Luma

I wanted people moving from Windows to Linux to feel at home on their first day. Luma keeps everyday tasks familiar, from launching apps and browsing files to switching between windows.

## Installation

Start with a working Arch Linux x86_64 installation, an internet connection, graphics drivers and a regular account with sudo access. On NVIDIA, enable DRM modesetting first.

The installer updates the system and may enable SDDM, Bluetooth and NetworkManager.

```bash
# For a first installation from GitHub
sudo pacman -Syu --needed git
git clone https://github.com/Mohammadwh/luma-engine.git
cd luma-engine
# For a local archive or repeat installation, run this from the project directory
bash scripts/install-arch.sh
```

Reboot and select **Luma (Eclipse 0.12.0)** on the sign-in screen.

The build log is in build-session/install-*.log. Use LUMA_JOBS=1 on low-memory machines. Repeat installation backs up the matching session under /usr/local/lib/.luma-backup.*. Custom greeter files and other display managers are preserved. Use a working graphics driver with DRM/KMS and enable 3D acceleration in a VM.

On a fresh system the installer selects the bundled Luma greeter for the first boot. Upgrades leave the selected theme, image and user profile unchanged. To opt in on an older installation with no local SDDM theme selection, run `sudo /usr/local/lib/luma-0.12.0/bin/luma-login-theme install-default`. This does not reset an existing profile.

### If the session returns to sign-in

Check `~/.local/share/sddm/wayland-session.log` and `sudo journalctl -b -u sddm` before retrying. If the primary GPU has no usable renderer, Luma switches to software mode automatically. To select it manually, try **Luma (Software)** in the session selector. This runs the desktop inside Weston using software rendering and still requires a working DRM/KMS display. It is slower and lacks native display configuration, screen sharing and some system controls. Choose **Luma (Eclipse 0.12.0)** to return to the native session.

## Desktop widgets and animated backgrounds

Open **Settings → Personalization → Desktop widgets**. The ii, iRiS, Python and Desktop collections run inside Luma. They keep the previous layout IDs, so existing placements survive upgrades. The 131 entries use native Luma designs and shared components. No Ryoku installation, copied configuration or QuickShell process is needed for them. The separate QuickShell settings page still manages external scripts.

- Search for **Line Equalizer** to display the playback waveform. It uses the default output monitor. The other spectrum styles use CAVA.
- Choose a city or GitHub username and press **Enable** to request weather or public activity. Each computer needs its own approval. Personal paths and cities stay out of exported themes.
- Bluetooth charge and CPU temperature require hardware reporting those values. EasyEffects presets require local presets. Click a card to use Notes, Tasks, chat, Maildir / IMAP, water reminders and music tools. Online calendars use a read-only HTTPS iCalendar subscription. See the [widget guide in Persian](docs/widget-services-fa.md).
- The Store opens with bundled designs offline. Third-party catalogs are optional and load only when selected. Legacy widget IDs remain for profile compatibility.

## Desktop controls in the current source

- **Settings → Personalization → Taskbar → Tray style** offers Fluent + Minimal (default), Fluent, Minimal and Glass. Drag the arrow, language, network, speaker, battery, clock or bell along any screen edge. Release outside the status area to cancel. Hidden devices keep their place. **Reset tray order** restores only the sequence.
- Quick Settings opens from network, sound or battery. Right-click each for its own menu. New notification banners briefly tilt the bell, respecting Do Not Disturb, Game Mode and disabled animations.
- **Win+Z** offers ten layouts. Press a digit again to cycle through its zones. Press **Space** or **Shift+Enter** to fill the other zones with Snap Assist. **Space** then skips a zone and **Esc** ends the sequence.
- **System → Game Mode** reduces background activity, glass, motion and ordinary notification banners. Automatic mode responds to any fullscreen application. The Quick Settings tile is optional.
- **System → Diagnostics & crash history** runs local checks. Review the last 64 incidents and explicitly choose a folder to save a private JSON report.
- **Terminal** offers twelve text logos rendered by Fastfetch with full and compact variants. Custom images remain supported.
- **Personalization → Motion & pointer** includes Lift and Focus. In **Windows & motion**, opt into application-specific controls for GTK and Firefox or request native frames for Code editors. Changes to those app profiles carry across sessions and desktops.

### Files, screen text and workspaces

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

## 0.12.0 essentials

### Settings → Updates

- **Check for updates** checks Luma and Arch independently. You can also check either source on its own. Arch previews use a temporary database. If a configured repository is offline, the preview identifies it and marks any cached results. **Upgrade all** runs a full `pacman -Syu --needed --noconfirm` against all configured pacman repositories after confirmation. AUR helpers are outside this workflow.
- **Install updates automatically** is off by default. Choose Luma, Arch packages, or both. Set a local time and a daily or weekly schedule, then save with administrator approval. A persistent systemd timer runs even when Settings is closed. A missed run can start after boot. Package upgrades may require manual intervention. Luma never reboots automatically.
- Pause background checks and installations for 1 or 4 hours, 1 day, 1 week or 30 days. Resume early at any time. Manual actions stay available. Pausing leaves an ongoing transaction alone. The separate daily check switch only controls notifications for the current user.
- Stable Luma downloads are checked against the SHA-256 in GitHub release metadata. Sign out and back in to use a new version. **Roll back** restores the previous desktop selection and switches automatic installation off. Installed packages and personal files stay in place.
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
