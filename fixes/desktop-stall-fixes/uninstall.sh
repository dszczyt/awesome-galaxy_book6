#!/bin/bash
# Remove everything installed by install.sh.
set -uo pipefail
[[ $EUID -eq 0 ]] || { echo "Run this with sudo." >&2; exit 1; }
name=desktop-stall-fixes ver=1.0

systemctl disable --now kswapd-watch.service desktop-stall-fixes.service
rm -f /etc/systemd/system/kswapd-watch.service /etc/systemd/system/desktop-stall-fixes.service
systemctl daemon-reload
for m in gpuvm_hotfix ttm_noreclaim xe_queue_hotfix xe_fbpin_hotfix; do
	if [[ -d /sys/module/$m ]]; then rmmod "$m"; fi
done
dkms remove "$name/$ver" --all
rm -rf "/usr/src/$name-$ver" "/usr/local/lib/$name"
echo "Everything is removed."
