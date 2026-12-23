#!/usr/bin/env bash
# Install an additional Wayland session on an existing Arch Linux system.
set -euo pipefail
cd "$(dirname "$0")/.."
if (( EUID == 0 )); then echo 'Run as your regular user with sudo access.' >&2; exit 1; fi
[[ -f /etc/arch-release && $(uname -m) == x86_64 ]] || { echo 'Requires Arch Linux x86_64.' >&2; exit 1; }
fail() { echo "Luma: $*" >&2; exit 1; }
[[ -d /run/systemd/system ]] || fail 'Boot the installed system before installing Luma.'
command -v sudo >/dev/null || fail 'Configure sudo access for your regular account first.'
export LUMA_JOBS="${LUMA_JOBS:-2}"
export LUMA_BUILD_DIR="${LUMA_BUILD_DIR:-$PWD/build-session}"
[[ $LUMA_JOBS =~ ^[1-9][0-9]*$ ]] || fail 'Invalid LUMA_JOBS'
mkdir -p "$LUMA_BUILD_DIR"
LUMA_BUILD_DIR=$(realpath "$LUMA_BUILD_DIR")
log="$LUMA_BUILD_DIR/install-$(date +%Y%m%d-%H%M%S).log"
exec > >(tee -a "$log") 2>&1
trap 'echo "Installation failed at line $LINENO. See $log" >&2' ERR
echo "Log: $log"
sudo -v
mapfile -t packages < <(sed 's/\r$//; /^$/d' scripts/arch-packages.txt)
if pacman -Qq rustup >/dev/null 2>&1; then
    for i in "${!packages[@]}"; do
        if [[ ${packages[i]} == rust ]]; then packages[i]=rustup; fi
    done
fi
echo '[1/5] Updating Arch and installing dependencies'
sudo pacman -Syu --needed "${packages[@]}"
if pacman -Qq rustup >/dev/null 2>&1; then
    rustup toolchain install stable --profile minimal
    export RUSTUP_TOOLCHAIN=stable
fi
for tool in cargo rustc ninja cmake dbus-run-session wayland-scanner Xwayland pkexec; do
    command -v "$tool" >/dev/null || fail "Missing $tool"
done
pkg-config --exists --print-errors wayland-client libpipewire-0.3 gio-unix-2.0 xkbcommon libinput libseat gbm
if [[ ! -d ${XDG_RUNTIME_DIR:-} ]]; then
    runtime=$(mktemp -d)
    export XDG_RUNTIME_DIR="$runtime"
    trap 'rm -rf -- "$runtime"' EXIT
fi
echo '[2/5] Checking login helper and building the desktop'
python scripts/test-login-theme.py
python scripts/test-spotlight.py
bash scripts/build-session.sh
stage="$LUMA_BUILD_DIR/stage"
echo '[3/5] Checking staged programs'
for app in luma-desktop luma-compositor luma-file-chooser luma-auth luma-cast.so; do
    libs=$(ldd "$stage/bin/$app")
    if grep -q 'not found' <<<"$libs"; then echo "$libs"; fail "Missing libraries for $app"; fi
done
echo '[4/5] Installing session and login theme'
dest=$(sed -n 's/^TryExec=//p' desktop/luma.desktop)
sudo bash scripts/install-session.sh "$stage" --upgrade
echo '[5/5] Configuring services for next boot'
test -x "$dest"
if [[ ! -e /etc/systemd/system/display-manager.service && ! -L /etc/systemd/system/display-manager.service ]]; then
    sudo systemctl enable sddm.service
    sudo systemctl set-default graphical.target
elif [[ $(basename "$(readlink -f /etc/systemd/system/display-manager.service)") != sddm.service ]]; then
    echo 'Existing display manager preserved. The Luma sign-in theme requires SDDM.'
elif [[ $(systemctl get-default) != graphical.target ]]; then
    sudo systemctl set-default graphical.target
fi
if ! systemctl is-enabled --quiet systemd-networkd.service && ! systemctl is-enabled --quiet iwd.service && ! systemctl is-enabled --quiet dhcpcd.service; then
    sudo systemctl enable NetworkManager.service
fi
sudo systemctl enable bluetooth.service
if ! compgen -G '/dev/dri/card*' >/dev/null; then
    echo 'WARNING: No DRM card detected. Check the GPU driver and VM 3D acceleration before rebooting.'
fi
echo 'If a VM returns to the greeter, try Luma (Software) in the session menu.'
echo 'Installation finished. Save your work, reboot and choose Luma (Eclipse) at sign-in.'
