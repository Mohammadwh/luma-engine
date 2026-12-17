#!/usr/bin/env bash
# Publish only the chooser interface and a Luma-specific preference.
# Keep the default portal and all other desktop configurations intact.
set -euo pipefail
umask 022
dest=${1:?Supply the installed Luma directory}
[[ $EUID == 0 && $dest =~ ^/usr/local/lib/luma-[0-9]+\.[0-9]+\.[0-9]+$ ]]
test -x "$dest/bin/luma-file-chooser"
test -f "$dest/share/luma/desktop/PortalChooser.qml"
source_dir="$dest/share/xdg-desktop-portal"
portal_dir=/usr/share/xdg-desktop-portal
service=org.freedesktop.impl.portal.desktop.luma
activation="/usr/share/dbus-1/services/$service.service"
pending=$(mktemp -d)
trap 'rm -rf -- "$pending"' EXIT
cat >"$pending/service" <<SERVICE
[D-BUS Service]
Name=$service
Exec=$dest/bin/luma-file-chooser
# Installed by Luma
SERVICE
for file in portals/luma.portal portals/lumacast.portal luma-portals.conf; do
    test -f "$source_dir/$file"
    target="$portal_dir/$file"
    # Upgrade only the exact configuration shipped by Luma 0.9.5.
    if [[ "$file" == luma-portals.conf && -f "$target" && ! -L "$target" ]] &&
        cmp -s "$target" <(sed '/^org.freedesktop.impl.portal.ScreenCast=lumacast$/d' "$source_dir/$file"); then
        continue
    fi
    if [[ -L "$target" ]] || { [[ -e "$target" ]] && ! cmp -s "$source_dir/$file" "$target"; }; then
        echo "Existing custom portal configuration left unchanged at $target" >&2
        exit 1
    fi
done
if [[ -L "$activation" ]] || { [[ -e "$activation" ]] && ! grep -Fxq '# Installed by Luma' "$activation"; }; then
    echo "Existing D-Bus configuration left unchanged at $activation" >&2
    exit 1
fi
install -Dm644 "$pending/service" "$activation"
install -Dm644 "$source_dir/portals/luma.portal" "$portal_dir/portals/luma.portal"
install -Dm644 "$source_dir/portals/lumacast.portal" "$portal_dir/portals/lumacast.portal"
install -Dm644 "$source_dir/luma-portals.conf" "$portal_dir/luma-portals.conf"
echo 'File chooser registered for Luma. Existing portal processes reload on restart.'
