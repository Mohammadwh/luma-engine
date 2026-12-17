#!/usr/bin/env bash
set -euo pipefail
stage="$(realpath -e "${1:-build-session/stage}")"
test -x "$stage/bin/luma-compositor"
test -x "$stage/bin/luma-desktop"
test -r "$stage/share/luma/desktop/wallpaper.png"
tmp="$(mktemp -d /tmp/luma-test.XXXXXX)"
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/home/Projects/Example"
env -i PATH="$stage/bin:/usr/local/bin:/usr/bin:/bin" XDG_RUNTIME_DIR="$tmp" HOME="$tmp/home" \
    XDG_CONFIG_HOME="$tmp/home/.config" SHELL=/bin/sh USER="$(id -un)" LANG=C.UTF-8 \
    LUMA_PRIVATE_PREVIEW=1 LIBGL_ALWAYS_SOFTWARE=1 QT_QUICK_BACKEND=software \
    DBUS_SESSION_BUS_ADDRESS="unix:path=$tmp/no-session-bus" python3 "$(dirname "$0")/test-session.py"
