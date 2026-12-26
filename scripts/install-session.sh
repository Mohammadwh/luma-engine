#!/usr/bin/env bash
# Keep upgrades independent of the selected SDDM theme and personal settings.
set -euo pipefail
umask 022
root="$(cd "$(dirname "$0")/.." && pwd)"
stage="$(realpath -e "${1:-$root/build-session/stage}")"
dest=/usr/local/lib/luma-0.17.0
sessions=/usr/share/wayland-sessions
entry="$sessions/luma-0.17.0.desktop"
if [[ $EUID != 0 ]]; then
    echo "Install as an administrator with sudo scripts/install-session.sh '$stage'" >&2
    exit 1
fi
# A compatible compositor follows a retired login entry automatically.
# For an explicitly deferred upgrade keep that entry until manual activation.
defer=false
if [[ $# -ge 3 ]]; then
    [[ $# == 3 && $2 == --upgrade && $3 == --defer-shell-refresh &&
       ! -e $dest && ! -L $dest && ! -e $entry && ! -L $entry ]] || {
        echo 'Deferred activation requires an upgrade to a new version.' >&2
        exit 1
    }
    defer=true
fi
# Only retire a stock older login entry. Keep its binaries for a one-step
# rollback and for clients still running until the next sign-in.
previous=
if [[ ${2:-} == --upgrade ]]; then
    for prior in "$sessions"/luma-[0-9]*.desktop; do
        [[ -f "$prior" && ! -L "$prior" && "$prior" != "$entry" ]] || continue
        name=$(basename "$prior" .desktop)
        [[ $name =~ ^luma-[0-9]+\.[0-9]+\.[0-9]+$ ]] || continue
        prefix=/usr/local/lib/$name
        [[ -d "$prefix" && ! -L "$prefix" && -x "$prefix/bin/luma-compositor" ]] || continue
        [[ $(stat -c %u "$prefix") == 0 ]] || continue
        cmp -s "$prefix/share/luma/luma.desktop" "$prior" || continue
        grep -Fxq "TryExec=$prefix/bin/luma-compositor" "$prior" || continue
        [[ "$(vercmp "${name#luma-}" "${dest##*/luma-}")" == -1 ]] || continue
        previous=$name
    done
fi
if "$defer" && [[ -z $previous ]]; then
    echo 'Could not identify the previous stock Luma session.' >&2
    exit 1
fi
upgrade=false
if [[ -n $previous && -d $dest && ! -L $dest && ! -e $entry && ! -L $entry &&
      -f $dest/PREVIOUS && $(cat "$dest/PREVIOUS") == "$previous" ]] &&
    cmp -s "$dest/share/luma/luma.desktop" "$root/desktop/luma.desktop"; then
    # A rollback leaves the newer version dormant.
    install -m644 "$dest/share/luma/luma.desktop" "$entry"
fi
if [[ -e "$dest" || -L "$dest" || -e "$entry" || -L "$entry" ]]; then
    if [[ ${2:-} != --upgrade || ! -d "$dest" || -L "$dest" || -L "$entry" ||
          ! -x "$dest/bin/luma-compositor" || ! -f "$entry" ]] ||
        ! cmp -s "$entry" "$root/desktop/luma.desktop"; then
        echo 'Existing installation is incomplete, customized or upgrade was not requested.' >&2
        exit 1
    fi
    upgrade=true
fi
test -s "$stage/share/luma/desktop/Languages.qml"
test -x "$stage/bin/luma-desktop"
test -x "$stage/bin/luma-file-chooser"
test -x "$stage/bin/luma-auth"
test -x "$stage/bin/luma-update"
test -x "$stage/bin/luma-widget-service"
for part in UpdatePanel UpdateCenter DropShelf FilePeek WorkspaceProfiles AssistPanel WidgetActions WaterTracker WidgetInbox MusicLyrics ChatSidebar \
            WallpaperApp WallpaperPreview WallpaperSaveSheet WallpaperMark; do
    test -s "$stage/share/luma/desktop/$part.qml"
done
test -s "$stage/share/luma/desktop/Authorize.qml"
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
for asset in FolderArtwork.qml ExplorerPlaceArt.qml IconPackPanel.qml LumaGlyph.qml icons/wallpaper.svg icons/fluent/{app-gear.svg,app-apps.svg,app-bell.svg,app-bluetooth.svg,app-console.svg,app-displays.svg,app-languages.svg,app-lock.svg,app-personalization.svg,app-refresh-cw.svg,app-user.svg,app-volume-2.svg,app-wifi.svg,line-search.svg,app-folder.svg,app-wallpaper.svg,app-download.svg,app-file.svg,app-grid.svg,app-hard-drive.svg,app-home.svg,app-image.svg,app-monitor.svg,app-video-camera.svg,LICENSE,SOURCES.txt} \
             SettingsHome.qml TerminalLogo.qml BackgroundGallery.qml QuickShellPage.qml QuickPanelEditor.qml CaptureFace.qml CaptureOptions.qml StartLogo.qml StartLogoEditor.qml StorePage.qml WidgetEditor.qml WidgetLayer.qml WidgetFace.qml NativeCard.qml Timepiece.qml Equalizer.qml WidgetCatalog.qml MediaOptions.qml {Feed,System,Planner,Decor,Photo}{Face,Options}.qml LoginEditor.qml LoginFace.qml LoginSync.qml LoginMotion.qml Enfield.qml BarHint.qml SmoothWheel.qml ExplorerStyle.qml TaskbarStyles.qml AppsPage.qml GeneralSettings.qml DeviceSettings.qml DisplayPage.qml GlassPane.qml TaskbarPreview.qml \
             fonts.conf WallpaperView.qml InteractiveSurface.qml WorkshopBrowser.qml interactive/{tidal-glass,ember-dunes}/{index.html,preview.webp} ScenePlayer.qml SceneGpuView.qml SceneShaders.js SceneRenderer.js \
             interactive/prism-tide/{project.json,scene.json,preview.webp,prism.obj,shaders/lagoon.frag,shaders/crystal.{vert,frag}} \
             interactive/moonlit-pines/{project.json,scene.pkg,preview.webp} Preference{Select,Row}.qml PalettePreview.qml ThemePreview.qml QuickPanel.qml QuickLabel.qml QuickButton.qml QuickSlider.qml QuickDetails.qml \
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
refresh_greeter=()
login_images=(login-eclipse.jpg login-bloom.jpg login-sunrise.jpg)
for image in "${login_images[@]}"; do
    test -s "$stage/share/luma/login/$image"
    cmp -s "$stage/share/luma/login/$image" "$stage/share/luma/desktop/$image"
done
stock_greeter=true
if [[ -e "$greeter" || -L "$greeter" ]]; then
    [[ -d "$greeter" && ! -L "$greeter" ]]
    install_greeter=false
fi
for part in Main.qml LoginFace.qml metadata.desktop theme.conf wallpaper.png; do
    test -f "$stage/share/luma/login/$part"
    if ! "$install_greeter"; then
        # Replace known, unmodified stock QML files as a matched pair.
        if [[ ${2:-} == --upgrade && ! -L "$greeter/$part" && -f "$greeter/$part" ]]; then
            digest=$(sha256sum "$greeter/$part" | cut -d' ' -f1)
            if { [[ "$part" == Main.qml ]] && [[ "$digest" =~ ^(98212ed7ca856dcaa53738cffa48640c3932b7283c37f94693638dab080816b3|b8fa3be896c0b626ad46378e75edc1ef7a664b9b0daa7a1854783be24330e6a8|dce93a1ab17fcaf5bfb86b8a9773f0342b1af7bf2109bab8399afe533e306a51|54734150c2f8ccdc5e2477483f1fa3b8be79b40b893a9bd4344f2edbb1a2f4ab|bb1ad276d36c567f99b6594cc17a83cd24993d643cf053a8b5c339fa5985609f|7cc77cfff0df816da6e8bd8d0a9dcd869ab32e65fedb14fb53a189facffcd758|22ac4f9b3d88dc4676b79ddb744917703b0c13ed0f2cf0d1dd1caa1a93a782ce|33bad8223d86f316dad6dd28ba691dde51031e137cc7122cb9e3759056dbebf5|e9f7d803d3022c2a65c8785cf1848f91a17f76986c15faa67ef2bdb67fdd4eca|41f3a97e38caf6445bd8b965e53c3375260928da0de987798738ac44ac9d51f2|f91d2ceefd1600c0e5f4bcb28896387933cf4b0df1c75e0388cbe59c24d682d6|18bb5c85cacf05771185a36f1d8e47e1e9a7b8f8e1a274692a14605bdf344aff|6b37a048b6cfba0e418f2b24224b8c5d03d29c1053b5a4f579a910ed2c2debc1)$ ]]; } ||
               { [[ "$part" == LoginFace.qml ]] && [[ "$digest" =~ ^(7c6a5f5cb0a31922cedf44dee3b34310b9476958923aad7b1263b41406d57461|0079be266919cd228846cd9afd69f48b8a719183b7a828006b3556fb3f865c72|f2565bb2ea88be91ed7a905e673267b11afbd185363b099c05478a662ab22aa2|f69e82a078973d18cc5bcf8e82672ea4798b6d85f9b40b8d6e3d11d872e6f0c7|80f0646fc6edb168c20ffe029a050b7874db6dcef6c342f194c2820d64b678ba|9ccf83e5bd824dda4c600d62b7cc2c10b4908d802afd54c37d7339ac141d7102|4610bc2cbf0dd1a7c820080a01573f34ec853be95ccdee8cd01f0beff4d2b583)$ ]]; } ||
               { [[ "$part" == theme.conf ]] && [[ "$digest" == 36a1475a1c6bd20a33cf2af82e7f684c60ebec89761477c6f1bf733b49a2ef04 ]]; }; then
                refresh_greeter+=("$part")
                continue
            fi
        fi
        [[ ! -L "$greeter/$part" && -f "$greeter/$part" ]] && cmp -s "$stage/share/luma/login/$part" "$greeter/$part" || {
            if "$upgrade" || [[ -n $previous ]]; then
                echo "Keeping customized greeter at $greeter ($part differs)." >&2
                stock_greeter=false
                refresh_greeter=()
                break
            fi
            echo "Existing login theme differs at $greeter/$part. No change made." >&2
            exit 1
        }
    fi
done
if "$stock_greeter" && ! "$install_greeter"; then
    for image in "${login_images[@]}"; do
        if [[ -L "$greeter/$image" || ( -e "$greeter/$image" && ! -f "$greeter/$image" ) ]]; then
            echo "Unexpected sign-in asset at $greeter/$image." >&2
            exit 1
        fi
    done
fi
test -x "$stage/bin/luma-login-theme"
test -x "$stage/bin/luma-spotlight"
test -x "$stage/bin/luma-terminal"
test -s "$stage/share/luma/desktop/luma.svg"
test -x "$stage/bin/luma-store"
test -x "$stage/bin/luma-backgrounds"
mkdir -p /usr/local/lib "$sessions"
pending=$(mktemp -d /usr/local/lib/.luma.XXXXXX)
trap 'rm -rf -- "$pending"' EXIT
install -d "$pending/bin" "$pending/share/luma/desktop/icons"
for app in luma-compositor luma-desktop luma-file-chooser luma-auth luma-widget-service luma-update; do
    install -m755 "$stage/bin/$app" "$pending/bin/"
done
install -m755 "$stage/bin/luma-cast" "$stage/bin/luma-cast.so" "$pending/bin/"
install -Dm644 "$stage/share/xdg-desktop-portal/portals/lumacast.portal" "$pending/share/xdg-desktop-portal/portals/lumacast.portal"
assets="$stage/share/luma/desktop"
install -Dm644 "$stage/share/luma/lock/shell.qml" "$pending/share/luma/lock/shell.qml"
install -m755 "$stage/bin/luma-terminal" "$stage/bin/luma-backgrounds" "$stage/bin/luma-spotlight" "$stage/bin/luma-login-theme" "$stage/bin/luma-store" "$pending/bin/"
install -m644 "$assets/glass.frag" "$assets/luma.svg" "$assets"/*.qml "$assets"/fonts.conf "$assets"/qmldir "$assets"/wallpaper.png "$pending/share/luma/desktop/"
for image in "${login_images[@]}"; do
    install -m644 "$assets/$image" "$pending/share/luma/desktop/"
done
install -d -m755 "$pending/share/luma/desktop/backgrounds"
install -m644 "$assets"/backgrounds/*.webp "$pending/share/luma/desktop/backgrounds/"
install -m644 "$assets"/{SceneShaders,SceneRenderer}.js "$pending/share/luma/desktop/"
for asset in project.json scene.json preview.webp prism.obj shaders/lagoon.frag shaders/crystal.{vert,frag}; do
    install -Dm644 "$assets/interactive/prism-tide/$asset" "$pending/share/luma/desktop/interactive/prism-tide/$asset"
done
for asset in scene.pkg project.json preview.webp; do
    install -Dm644 "$assets/interactive/moonlit-pines/$asset" "$pending/share/luma/desktop/interactive/moonlit-pines/$asset"
done
for name in tidal-glass ember-dunes; do
    for asset in index.html preview.webp; do
        install -Dm644 "$assets/interactive/$name/$asset" "$pending/share/luma/desktop/interactive/$name/$asset"
    done
done
for name in win-bloom-{light,dark} win-captured-{1..4}; do
    install -Dm644 "$assets/backgrounds/$name.jpg" "$pending/share/luma/desktop/backgrounds/$name.jpg"
done
for name in borealis eclipse silk solstice eclipse-night blue-bloom \
            win-{glow,sunrise,flow}-{1..4}; do
    for ext in mp4 webp; do
        install -Dm644 "$assets/motion/$name.$ext" "$pending/share/luma/desktop/motion/$name.$ext"
    done
done
for name in luma planet code terminal photos browser music cube; do
    install -Dm644 "$assets/logos/$name.png" "$pending/share/luma/desktop/logos/$name.png"
done
install -m644 "$assets"/icons/*.svg "$pending/share/luma/desktop/icons/"
install -d "$pending/share/luma/desktop/icons/fluent"
install -m644 "$assets"/icons/fluent/{*.svg,LICENSE,SOURCES.txt} "$pending/share/luma/desktop/icons/fluent/"
for asset in applications/luma-files.desktop applications/luma-photos.desktop applications/luma-wallpaper.desktop \
             applications/luma-mimeapps.list icons/hicolor/scalable/apps/luma-wallpaper.svg \
             xdg-desktop-portal/portals/luma.portal xdg-desktop-portal/luma-portals.conf luma/firefox/luma-caption.css \
             themes/LumaEclipse/index.theme themes/LumaEclipse/gtk-{3,4}.0/gtk.css themes/LumaEclipse/assets/{minimize,maximize,restore,close}.svg; do
    install -Dm644 "$stage/share/$asset" "$pending/share/$asset"
done
# Optional isolated runtime for systems without a system copy of LayerShellQt.
if [[ -f "$stage/lib/libLayerShellQtInterface.so.6" ]]; then
    install -Dm755 "$stage/lib/libLayerShellQtInterface.so.6" "$pending/lib/libLayerShellQtInterface.so.6"
fi
install -Dm644 "$root/desktop/Enfield.LICENSE" "$pending/share/licenses/Luma/Enfield.txt"
install -Dm644 "$root/compositor/LICENSE.smithay" "$pending/share/licenses/Luma/Smithay.txt"
install -Dm644 "$root/desktop/luma.desktop" "$pending/share/luma/luma.desktop"
bash "$root/scripts/install-gtk-layout.sh"
install -m755 "$root/scripts/luma-firefox-theme" "$root/scripts/luma-software" "$pending/bin/"
install -m644 "$root/desktop/luma-software.ini" "$pending/share/luma/"
if [[ -s "$root/REVISION" ]] && grep -qxE '[0-9a-f]{40}' "$root/REVISION"; then
    install -m644 "$root/REVISION" "$pending/REVISION"
elif [[ -s "$stage/REVISION" ]] && grep -qxE '[0-9a-f]{40}' "$stage/REVISION"; then
    install -m644 "$stage/REVISION" "$pending/REVISION"
fi
if [[ -s "$root/RELEASE" ]] && grep -qxE 'v[0-9]+[.][0-9]+[.][0-9]+(-r[0-9]+)?' "$root/RELEASE"; then
    install -m644 "$root/RELEASE" "$pending/RELEASE"
else
    echo "v${dest##*/luma-}" > "$pending/RELEASE"
fi
if "$defer"; then
    echo "$previous" > "$pending/DEFERRED"
elif [[ -n $previous ]]; then
    echo "$previous" > "$pending/PREVIOUS"
elif "$upgrade" && [[ -s "$dest/PREVIOUS" ]]; then
    install -m644 "$dest/PREVIOUS" "$pending/PREVIOUS"
fi
install -m755 "$root/scripts/install-file-portal.sh" "$pending/bin/luma-register-portal"
# Only protocol-compatible shells may replace a running desktop in place.
printf '1\n' > "$pending/SHELL_API"
chmod 755 "$pending"
backup=$(mktemp -d /usr/local/lib/.luma-backup.XXXXXX)
rollback() {
    local rc=$?
    trap - EXIT
    if [[ -d "$backup/session" ]]; then
        if [[ -d "$dest" ]]; then mv -T "$dest" "$backup/failed"; fi
        mv -T "$backup/session" "$dest"
    elif ! "$upgrade" && [[ ! -d "$pending" ]]; then
        rm -f -- "$entry"
        mv -T "$dest" "$backup/failed"
    fi
    for part in Main.qml LoginFace.qml theme.conf; do
        if [[ -f "$backup/$part" ]]; then install -m644 "$backup/$part" "$greeter/$part"; fi
    done
    rm -rf -- "$pending"
    echo "Installation interrupted. Check $backup" >&2
    exit "$rc"
}
trap rollback EXIT
if "$upgrade"; then
    # /proc/self/exe follows the rename. Running compositors launch Snip and
    # other helpers next to their own binary, even after an in-place upgrade.
    # Allow only owners of live Luma processes to traverse the backup parent.
    declare -A granted=()
    for proc in /proc/[0-9]*; do
        [[ "$proc/exe" -ef "$dest/bin/luma-compositor" ||
           "$proc/exe" -ef "$dest/bin/luma-desktop" ||
           "$proc/exe" -ef "$dest/bin/luma-file-chooser" ]] || continue
        owner=$(stat -c %u "$proc") || continue
        [[ "$owner" != 0 && -z ${granted[$owner]:-} ]] || continue
        setfacl -m "u:$owner:--x" "$backup"
        granted[$owner]=1
    done
    mv -T "$dest" "$backup/session"
fi
mv -T "$pending" "$dest"
if ! "$upgrade"; then install -m644 "$dest/share/luma/luma.desktop" "$entry"; fi
if "$install_greeter"; then install -d -m755 "$greeter"; fi
if "$stock_greeter"; then
    for image in "${login_images[@]}"; do
        if [[ ! -e "$greeter/$image" ]]; then
            install -m644 "$stage/share/luma/login/$image" "$greeter/$image"
        fi
    done
fi
if "$install_greeter"; then
    install -m644 "$stage"/share/luma/login/{Main.qml,LoginFace.qml,metadata.desktop,theme.conf,wallpaper.png} "$greeter/"
elif (( ${#refresh_greeter[@]} )); then
    # Back up all files before touching either, then replace atomically.
    for part in "${refresh_greeter[@]}"; do
        install -m600 "$greeter/$part" "$backup/$part"
    done
    for part in "${refresh_greeter[@]}"; do
        temp=$(mktemp "$greeter/.$part.XXXXXX")
        install -m644 "$stage/share/luma/login/$part" "$temp"
        mv -T "$temp" "$greeter/$part"
    done
fi
bash "$root/scripts/install-file-portal.sh" "$dest"
# Never reselect a theme on upgrade, including after an intentional Restore.
if ! "$upgrade" && "$install_greeter" && [[ -z $previous ]]; then
    "$dest/bin/luma-login-theme" install-default
else
    echo 'Keeping the existing sign-in theme and personalization.'
fi
if "$stock_greeter"; then
    "$dest/bin/luma-login-theme" prepare-spotlight
fi
if "$defer"; then
    echo "Keeping $previous active. When ready, run sudo $dest/bin/luma-update activate"
elif [[ -n $previous ]]; then
    rm -- "$sessions/$previous.desktop"
    echo "Saved $previous as the rollback version."
fi
trap - EXIT
# Only refresh an existing opt-in. A new installation never starts a timer.
if [[ -f /var/lib/luma-update/schedule.json ]]; then
    "$dest/bin/luma-update" rebind >/dev/null || echo "Check the automatic update schedule in Settings." >&2
fi
if ! rmdir "$backup" 2>/dev/null; then echo "Previous files saved in $backup"; fi
echo 'Luma (Eclipse 0.17.0) is now available in the session chooser.'
