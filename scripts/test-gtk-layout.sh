#!/usr/bin/env bash
# Exercise the same vendor override without installing it or touching user preferences.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
schemas=/usr/share/glib-2.0/schemas
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
cp "$schemas"/org.gnome.desktop.{wm.preferences.gschema,enums}.xml "$tmp/"
export GSETTINGS_SCHEMA_DIR="$tmp" GSETTINGS_BACKEND=memory
layout() {
    XDG_CURRENT_DESKTOP="$1" gsettings get org.gnome.desktop.wm.preferences button-layout
}
glib-compile-schemas --strict "$tmp"
before="$(layout Hyprland)"
cp "$root/desktop/55-luma.gschema.override" "$tmp/"
glib-compile-schemas --strict "$tmp"
[[ "$(layout Luma)" == "'appmenu:minimize,maximize,close'" ]]
for desktop in Hyprland niri GNOME ''; do
    [[ "$(layout "$desktop")" == "$before" ]]
done
echo 'GTK button layout passed for Luma and unaffected desktops.'
