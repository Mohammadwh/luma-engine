#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
dest="${XDG_CONFIG_HOME:-$HOME/.config}/kitty"
mkdir -p "$dest"
if [[ -e "$dest/kitty.conf" || -L "$dest/kitty.conf" ]]; then
    echo 'Existing Kitty config preserved. To enable tabs, include desktop/kitty-tabs.conf in your Kitty config.'
    exit 0
fi
umask 077
set -C
cat desktop/kitty-tabs.conf >"$dest/kitty.conf"
