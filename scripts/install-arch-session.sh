#!/usr/bin/env bash
# Shared entry point for the source and binary Arch installers. The updater
# calls install-session.sh directly and never changes boot services.
set -euo pipefail
cd "$(dirname "$0")/.."
fresh=true
if compgen -G '/usr/local/lib/luma-[0-9]*/bin/luma-compositor' >/dev/null; then
    fresh=false
fi
bash scripts/install-session.sh "${1:?Missing Luma stage}" --upgrade
if ! "$fresh"; then
    echo 'Keeping existing boot services on upgrade.'
    exit 0
fi

# Configure the next boot only. This also works inside an Arch chroot.
manager=/etc/systemd/system/display-manager.service
if [[ ! -e $manager && ! -L $manager ]]; then
    systemctl --root=/ enable sddm.service
    systemctl --root=/ set-default graphical.target
elif [[ $(basename "$(readlink -f "$manager")") != sddm.service ]]; then
    echo 'Existing display manager preserved. The Luma sign-in theme requires SDDM.'
elif [[ $(systemctl --root=/ get-default) != graphical.target ]]; then
    systemctl --root=/ set-default graphical.target
fi

network_services=(NetworkManager.service systemd-networkd.service iwd.service dhcpcd.service connman.service)
if ! systemctl --root=/ is-enabled --quiet "${network_services[@]}" 2>/dev/null &&
   ! { [[ -d /run/systemd/system ]] && systemctl is-active --quiet "${network_services[@]}"; }; then
    systemctl --root=/ enable NetworkManager.service
fi
systemctl --root=/ enable bluetooth.service
