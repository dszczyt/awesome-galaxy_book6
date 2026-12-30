#!/bin/bash
# Install the desktop stall fixes. Undo with uninstall.sh.
set -euo pipefail
[[ $EUID -eq 0 ]] || { echo "Run this with sudo." >&2; exit 1; }
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
name=desktop-stall-fixes ver=1.0
lib=/usr/local/lib/$name

# Re-running the installer replaces a previous copy.
# No "| grep -q" here: it can kill dkms with SIGPIPE, which pipefail reports as
# a failure, and the previous copy would then be kept.
if [[ -n $(dkms status "$name/$ver" 2>/dev/null) ]]; then
	dkms remove "$name/$ver" --all
fi
rm -rf "/usr/src/$name-$ver"
install -d "/usr/src/$name-$ver" "$lib"
install -m 644 "$here"/src/* "/usr/src/$name-$ver/"

dkms add "$name/$ver"
built=0
for dir in /usr/lib/modules/7.[34].*-arch* /usr/lib/modules/7.4.0-[0-9]*-mainline; do
	[[ -e $dir/build/Module.symvers && -e $dir/vmlinuz ]] || continue
	dkms install "$name/$ver" -k "${dir##*/}"
	built=$((built + 1))
done
((built)) || { echo "No 7.3 or 7.4 kernel with its headers: nothing was enabled." >&2; exit 1; }

install -m 755 "$here/kswapd-watch" "$here/uninstall.sh" "$lib/"
install -m 644 "$here/desktop-stall-fixes.service" "$here/kswapd-watch.service" /etc/systemd/system/
systemctl daemon-reload
# The modules may already be loaded by hand: only enable them for next boot.
systemctl enable desktop-stall-fixes.service
systemctl enable kswapd-watch.service
systemctl restart kswapd-watch.service

echo
echo "Installed for $built kernel(s). The modules load at the next boot, kswapd-watch is running."
echo "To remove everything: sudo $lib/uninstall.sh"
