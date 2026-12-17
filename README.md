# Luma Eclipse

## Why I built Luma

I wanted people moving from Windows to Linux to feel at home on their first day. Luma keeps everyday tasks familiar, from launching apps and browsing files to switching between windows.

## Installation

Start with a working Arch Linux x86_64 installation, an internet connection, graphics drivers and a regular account with sudo access. On NVIDIA, enable DRM modesetting first.

The installer updates the system and may enable SDDM, Bluetooth and NetworkManager.

```bash
sudo pacman -Syu --needed git
git clone https://github.com/Mohammadwh/luma-engine.git
cd luma-engine
./scripts/install-arch.sh
```

Reboot and select **Luma (Eclipse 0.10.3)** on the sign-in screen.

## Screenshots

![Luma desktop with the taskbar menu open](docs/taskbar.jpg)

| File manager | Task View |
| --- | --- |
| ![View options in Files](docs/view.jpg) | ![Four virtual desktops in Task View](docs/task-view.jpg) |
| **Photos** | **Screenshot tool** |
| ![An image open in Luma Photos](docs/photos.jpg) | ![Selecting an area of the desktop to capture](docs/snip.jpg) |
