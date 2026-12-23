#!/usr/bin/env bash
# Install Luma's GTK decoration theme and GTK window-button defaults.
# Never write to a user's dconf database.
set -euo pipefail
umask 022
root="$(cd "$(dirname "$0")/.." && pwd)"
schemas=/usr/share/glib-2.0/schemas
name=55-luma.gschema.override
source_file="$root/desktop/$name"
dest="$schemas/$name"
theme_source="$root/desktop/themes/LumaEclipse"
theme_dest="/usr/local/share/themes/LumaEclipse"

if [[ $EUID != 0 ]]; then
    echo 'Run sudo scripts/install-gtk-layout.sh to install the GTK layout.' >&2
    exit 1
fi

# Validate the complete theme before changing any system files. Existing
# customized files are preserved rather than silently overwritten.
assets=(index.theme gtk-3.0/gtk.css gtk-4.0/gtk.css assets/minimize.svg assets/maximize.svg assets/restore.svg assets/close.svg)
for relative in "${assets[@]}"; do
    source="$theme_source/$relative"
    target="$theme_dest/$relative"
    [[ -s "$source" ]] || { echo "Missing Luma GTK theme asset: $source" >&2; exit 1; }
    if [[ -L "$theme_dest/${relative%/*}" || -L "$target" || ( -e "$target" && ! -f "$target" ) ]]; then
        echo "Refusing an unsafe GTK theme path at $target." >&2
        exit 1
    fi
    if [[ -f "$target" ]] && ! cmp -s "$source" "$target"; then
        # Accept only known, unmodified GTK stylesheets from the previous release.
        case "$relative:$(sha256sum "$target" | cut -d' ' -f1)" in
            gtk-3.0/gtk.css:be8c5fa9631803a12284f6932e4cde4d12de3576cad481a68692360fb1d84b71|\
            gtk-3.0/gtk.css:71e3e9857b0b57aabd1982fc87589df3ff7eaf818b19af24a535b41287a65eb9|\
            gtk-4.0/gtk.css:101a996cfe4cf9cb671486a0689e20c287f2ea80862341ba11bc8984d8eac154) continue ;;
        esac
        echo "Refusing to replace a customized GTK theme file at $target." >&2
        exit 1
    fi
done
if [[ -L "$theme_dest" || ( -e "$theme_dest" && ! -d "$theme_dest" ) ]]; then
    echo "Refusing to replace a non-directory GTK theme at $theme_dest." >&2
    exit 1
fi

# Install the optional GTK button-layout default when the schemas are present.
if [[ -r "$schemas/org.gnome.desktop.wm.preferences.gschema.xml" ]] && command -v glib-compile-schemas >/dev/null; then
    if [[ -L "$dest" ]] || { [[ -e "$dest" ]] && ! cmp -s "$source_file" "$dest"; }; then
        echo "Refusing to replace a different GTK override at $dest." >&2
        exit 1
    fi
    if [[ ! -e "$dest" ]]; then
        install -m644 "$source_file" "$dest"
        trap 'rm -f -- "$dest"' EXIT
    fi
    glib-compile-schemas --strict "$schemas"
    trap - EXIT
else
    echo 'GTK schema defaults skipped: install gsettings-desktop-schemas and GLib to enable them.' >&2
fi

for relative in "${assets[@]}"; do
    install -Dm644 "$theme_source/$relative" "$theme_dest/$relative"
done

echo 'Luma GTK title-bar theme installed. Select LumaEclipse in GTK appearance settings and reopen GTK apps.'
