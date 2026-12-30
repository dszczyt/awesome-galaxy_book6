#!/bin/bash
# Run with sudo from the desktop session. /etc/pam.d/sudo is changed last, and only
# if polkit is proven to ask for authentication.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"

pam=/etc/pam.d/sudo
helper=/usr/local/lib/sudo-polkit-auth
action=local.sudo.authenticate
die() { echo "ABORTED, $pam not changed: $*" >&2; exit 1; }

[[ $EUID -eq 0 && ${SUDO_UID:-0} -ne 0 ]] || die "run it with sudo, from your own account"
! grep -q "$helper" "$pam" || die "already installed"
grep -qx '#%PAM-1.0' "$pam" || die "unexpected content in $pam"

install -D -o root -g root -m 755 sudo-polkit-auth "$helper"

# polkitd only rescans when it sees a .policy file change, and it starts watching a
# directory created after its startup a few seconds late: write the file again
# until it is noticed.
for _ in {1..10}; do
  install -D -o root -g root -m 644 local.sudo.policy "/etc/polkit-1/actions/$action.policy"
  sleep 2
  pkaction --action-id "$action" >/dev/null 2>&1 && break
done
pkaction --action-id "$action" >/dev/null || die "polkit does not see the action"

# Without interaction pkcheck must answer 2 (authentication required). 0 would mean
# that a local rule grants the action, so sudo would need no password at all.
pid=$(pgrep -o -u "$SUDO_UID" -x plasmashell) || die "plasmashell is not running"
stat=$(<"/proc/$pid/stat")
read -ra fields <<<"${stat##*) }"
rc=0
pkcheck --action-id "$action" --process "$pid,${fields[19]},$SUDO_UID" >/dev/null 2>&1 || rc=$?
[[ $rc -eq 2 ]] || die "pkcheck returned $rc instead of 2"

cp -p "$pam" /root/pam-sudo.bak
sed -i "0,/^#%PAM-1.0\$/s||&\nauth        sufficient      pam_exec.so quiet seteuid $helper|" "$pam"
echo "Installed. Backup: /root/pam-sudo.bak"
cat "$pam"
