#!/usr/bin/env bash
# Install an additional Wayland session on an existing Arch Linux system.
set -euo pipefail
cd "$(dirname "$0")/.."
if (( EUID == 0 )); then echo 'Run as your regular user with sudo access.' >&2; exit 1; fi
[[ -f /etc/arch-release && $(uname -m) == x86_64 ]] || { echo 'Requires Arch Linux x86_64.' >&2; exit 1; }
command -v sudo >/dev/null
mapfile -t packages < scripts/arch-packages.txt
dest=$(sed -n 's/^TryExec=//p' desktop/luma.desktop)
if [[ -x "$dest" ]]; then echo "Already installed at $dest"; exit 0; fi
sudo pacman -Syu --needed "${packages[@]}"
export LUMA_JOBS="${LUMA_JOBS:-2}"
export LUMA_BUILD_DIR="${LUMA_BUILD_DIR:-$PWD/build-session}"
scripts/build-session.sh
sudo scripts/install-session.sh "$LUMA_BUILD_DIR/stage"
test -x "$dest"
if [[ ! -e /etc/systemd/system/display-manager.service && ! -L /etc/systemd/system/display-manager.service ]]; then
    sudo systemctl enable sddm.service
    sudo systemctl set-default graphical.target
fi
if ! systemctl is-enabled --quiet systemd-networkd.service && ! systemctl is-enabled --quiet iwd.service; then
    sudo systemctl enable NetworkManager.service
fi
sudo systemctl enable bluetooth.service
echo 'Installation finished. Save your work, reboot and choose Luma (Eclipse) at sign-in.'
