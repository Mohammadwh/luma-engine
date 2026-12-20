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

Reboot and select **Luma (Eclipse 0.10.3)** on the sign-in screen.

The build log is in build-session/install-*.log. Use LUMA_JOBS=1 on low-memory machines. Repeat installation backs up the matching session under /usr/local/lib/.luma-backup.*. Custom greeter files and other display managers are preserved. Use a working graphics driver with DRM/KMS and enable 3D acceleration in a VM.

On a fresh system the installer selects the bundled Luma greeter for the first boot. Upgrades leave the selected theme, image and user profile unchanged. To opt in on an older installation with no local SDDM theme selection, run `sudo /usr/local/lib/luma-0.10.3/bin/luma-login-theme install-default`. This does not reset an existing profile.

### If the session returns to sign-in

Check `~/.local/share/sddm/wayland-session.log` and `sudo journalctl -b -u sddm` before retrying. If the primary GPU has no usable renderer, Luma switches to software mode automatically. To select it manually, try **Luma (Software)** in the session selector. This runs the desktop inside Weston using software rendering and still requires a working DRM/KMS display. It is slower and lacks native display configuration, screen sharing and some system controls. Choose **Luma (Eclipse 0.10.3)** to return to the native session.

## Desktop widgets and animated backgrounds

Open **Settings → Personalization → Desktop widgets**. The ii, iRiS, Python and Desktop collections run inside Luma. They keep the previous layout IDs, so existing placements survive upgrades. The 131 entries use native Luma designs and shared components. No Ryoku installation, copied configuration or QuickShell process is needed for them. The separate QuickShell settings page still manages external scripts.

- Search for **Line Equalizer** to display the playback waveform. It uses the default output monitor. The other spectrum styles use CAVA.
- Choose a city or GitHub username and press **Enable** to request weather or public activity. Each computer needs its own approval. Personal paths and cities stay out of exported themes.
- Bluetooth charge and CPU temperature require hardware reporting those values. The inbox displays the new-message count from `~/Maildir/new` when available. Mail and AI shortcuts open the default mail handler and ChatGPT respectively. EasyEffects presets require EasyEffects and a locally installed preset.
- Choose **Personalization → Background → Picture or video** for a local animated GIF, WebP or video. Videos loop silently. Selecting a file stops slideshow rotation.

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
