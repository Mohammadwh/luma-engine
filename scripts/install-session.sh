#!/usr/bin/env bash
# Install a new SDDM choice without changing any existing session or greeter settings.
set -euo pipefail
umask 022
root="$(cd "$(dirname "$0")/.." && pwd)"
stage="$(realpath -e "${1:-$root/build-session/stage}")"
dest=/usr/local/lib/luma-0.10.3
sessions=/usr/share/wayland-sessions
entry="$sessions/luma-0.10.3.desktop"
if [[ $EUID != 0 ]]; then
    echo "Install as an administrator with sudo scripts/install-session.sh '$stage'" >&2
    exit 1
fi
if [[ -e "$dest" || -L "$dest" || -e "$entry" || -L "$entry" ]]; then
    echo 'An existing Luma installation was found. No files have been changed.' >&2
    exit 1
fi
test -x "$stage/bin/luma-desktop"
test -x "$stage/bin/luma-file-chooser"
test -f "$stage/share/xdg-desktop-portal/portals/luma.portal"
test -x "$stage/bin/luma-compositor"
test -f "$stage/share/luma/desktop/Theme.qml"
test -f "$stage/share/luma/desktop/Photos.qml"
test -f "$stage/share/luma/desktop/PowerPanel.qml"
test -f "$stage/share/luma/desktop/CalendarPanel.qml"
test -f "$stage/share/luma/desktop/TaskMenu.qml"
test -f "$stage/share/luma/desktop/Launcher.qml"
test -f "$stage/share/luma/desktop/Personalization.qml"
test -f "$stage/share/luma/desktop/Snip.qml"
for asset in SettingsHome.qml TerminalLogo.qml BackgroundGallery.qml QuickShellPage.qml QuickPanelEditor.qml CaptureFace.qml CaptureOptions.qml StartLogo.qml StartLogoEditor.qml StorePage.qml WidgetEditor.qml WidgetLayer.qml WidgetFace.qml WidgetCatalog.qml MediaOptions.qml {Feed,System,Planner,Decor,Photo}{Face,Options}.qml LoginEditor.qml LoginFace.qml LoginSync.qml BarHint.qml SmoothWheel.qml ExplorerStyle.qml TaskbarStyles.qml AppsPage.qml GeneralSettings.qml DeviceSettings.qml DisplayPage.qml GlassPane.qml TaskbarPreview.qml \
             fonts.conf WallpaperView.qml Preference{Select,Row}.qml PalettePreview.qml ThemePreview.qml QuickPanel.qml QuickLabel.qml QuickButton.qml QuickSlider.qml QuickDetails.qml \
             ProfileManager.qml ShortcutEditor.qml ClipboardPanel.qml EditMenu.qml ShellMenu.qml AppMenu.qml \
             ArchiveDialog.qml OpenWithDialog.qml PortalChooser.qml LumaPicker.qml AccentDialog.qml icons/archive.svg \
             TaskPreviews.qml TrayPanel.qml Notification{Card,Toasts,Center}.qml; do
    test -f "$stage/share/luma/desktop/$asset"
done
for bg in arch bloom atlas tide; do test -s "$stage/share/luma/desktop/backgrounds/$bg.webp"; done
test -f "$stage/share/luma/desktop/wallpaper.png"
greeter=/usr/share/sddm/themes/luma-eclipse
# A previous version can share exactly the same SDDM files. Never overwrite
# a modified greeter or its user settings during a desktop upgrade.
install_greeter=true
if [[ -e "$greeter" || -L "$greeter" ]]; then
    [[ -d "$greeter" && ! -L "$greeter" ]]
    install_greeter=false
fi
for part in Main.qml LoginFace.qml metadata.desktop theme.conf wallpaper.png; do
    test -f "$stage/share/luma/login/$part"
    if ! "$install_greeter"; then
        [[ ! -L "$greeter/$part" && -f "$greeter/$part" ]] && cmp -s "$stage/share/luma/login/$part" "$greeter/$part" || {
            echo "Existing login theme differs at $greeter/$part. No change made." >&2
            exit 1
        }
    fi
done
test -x "$stage/bin/luma-login-theme"
test -x "$stage/bin/luma-terminal"
test -s "$stage/share/luma/desktop/luma.svg"
test -x "$stage/bin/luma-store"
test -x "$stage/bin/luma-backgrounds"
mkdir -p /usr/local/lib "$sessions"
pending=$(mktemp -d /usr/local/lib/.luma.XXXXXX)
trap 'rm -rf -- "$pending"' EXIT
install -d "$pending/bin" "$pending/share/luma/desktop/icons"
for app in luma-compositor luma-desktop luma-file-chooser; do
    install -m755 "$stage/bin/$app" "$pending/bin/"
done
install -m755 "$stage/bin/luma-cast" "$stage/bin/luma-cast.so" "$pending/bin/"
install -Dm644 "$stage/share/xdg-desktop-portal/portals/lumacast.portal" "$pending/share/xdg-desktop-portal/portals/lumacast.portal"
assets="$stage/share/luma/desktop"
install -m755 "$stage/bin/luma-terminal" "$stage/bin/luma-backgrounds" "$stage/bin/luma-login-theme" "$stage/bin/luma-store" "$pending/bin/"
install -m644 "$assets/luma.svg" "$assets"/*.qml "$assets"/fonts.conf "$assets"/qmldir "$assets"/wallpaper.png "$pending/share/luma/desktop/"
install -d -m755 "$pending/share/luma/desktop/backgrounds"
install -m644 "$assets"/backgrounds/*.webp "$pending/share/luma/desktop/backgrounds/"
install -m644 "$assets"/icons/*.svg "$pending/share/luma/desktop/icons/"
for asset in applications/luma-files.desktop applications/luma-photos.desktop applications/luma-mimeapps.list \
             xdg-desktop-portal/portals/luma.portal xdg-desktop-portal/luma-portals.conf luma/firefox/luma-caption.css \
             themes/LumaEclipse/gtk-{3,4}.0/gtk.css themes/LumaEclipse/assets/{minimize,maximize,restore,close}.svg; do
    install -Dm644 "$stage/share/$asset" "$pending/share/$asset"
done
# Optional isolated runtime for systems without a system copy of LayerShellQt.
if [[ -f "$stage/lib/libLayerShellQtInterface.so.6" ]]; then
    install -Dm755 "$stage/lib/libLayerShellQtInterface.so.6" "$pending/lib/libLayerShellQtInterface.so.6"
fi
install -Dm644 "$root/compositor/LICENSE.smithay" "$pending/share/licenses/Luma/Smithay.txt"
install -Dm644 "$root/desktop/luma.desktop" "$pending/share/luma/luma.desktop"
"$root/scripts/install-gtk-layout.sh"
chmod 755 "$pending"
mv -T "$pending" "$dest"
trap - EXIT
install -m644 "$dest/share/luma/luma.desktop" "$entry"
# Installing makes the SDDM theme available. Activation and restoration
# are separate authenticated actions in Settings.
if "$install_greeter"; then
    install -d -m755 "$greeter"
    install -m644 "$stage"/share/luma/login/{Main.qml,LoginFace.qml,metadata.desktop,theme.conf,wallpaper.png} "$greeter/"
fi
"$root/scripts/install-file-portal.sh" "$dest"
echo 'Luma (Eclipse 0.10.3) is now available in the session chooser.'
