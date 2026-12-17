#!/usr/bin/env bash
# Install a desktop-specific GTK 3 default. Never write to a user's dconf database.
set -euo pipefail
umask 022
root="$(cd "$(dirname "$0")/.." && pwd)"
schemas=/usr/share/glib-2.0/schemas
name=55-luma.gschema.override
source_file="$root/desktop/$name"
dest="$schemas/$name"

if [[ ! -r "$schemas/org.gnome.desktop.wm.preferences.gschema.xml" ]] ||
   ! command -v glib-compile-schemas >/dev/null; then
    echo 'Skipping the optional GTK layout. Install gsettings-desktop-schemas and GLib to enable it.' >&2
    exit 0
fi

if [[ $EUID != 0 ]]; then
    echo 'Run sudo scripts/install-gtk-layout.sh to install the GTK layout.' >&2
    exit 1
fi
if [[ -L "$dest" ]] || { [[ -e "$dest" ]] && ! cmp -s "$source_file" "$dest"; }; then
    echo "Refusing to replace a different GTK override at $dest." >&2
    exit 1
fi
if [[ ! -e "$dest" ]]; then
    # Only roll back a file added by this invocation if validation fails.
    install -m644 "$source_file" "$dest"
    trap 'rm -f -- "$dest"' EXIT
fi
glib-compile-schemas --strict "$schemas"
trap - EXIT
echo 'GTK title bar defaults installed for Luma. Reopen running GTK apps to pick them up.'
