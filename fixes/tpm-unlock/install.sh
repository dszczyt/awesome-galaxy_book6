#!/bin/bash
# Unlock the LUKS disk with the TPM, across kernel updates: the TPM accepts any
# boot image signed with a local key. The disk passphrase and the recovery key
# are not touched.
#
# The signed policy covers PCR 11 only, which anybody can reproduce with their
# own boot loader. Secure Boot (PCR 7) is what stops them, so it is required.
set -euo pipefail
[[ $EUID == 0 ]] || { echo "Run this with sudo." >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
conf=/etc/mkinitcpio.conf
priv=/etc/systemd/tpm2-pcr-private-key.pem
pub=/etc/systemd/tpm2-pcr-public-key.pem
stop() { echo "STOPPED: $1" >&2; exit 1; }

# The last byte of the variable is 1 when Secure Boot is on.
sb=/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c
[[ $(tail -c1 "$sb" 2>/dev/null | od -An -tu1 | tr -d ' ') == 1 ]] ||
	stop "Secure Boot is off, so the TPM would give the disk key to anybody. Nothing was changed."

disk=/dev/disk/by-partuuid/$(sed -n 's/.*cryptdevice=PARTUUID=\([^: ]*\):.*/\1/p' /etc/kernel/cmdline)
cryptsetup isLuks "$disk" || stop "encrypted disk not found, nothing was changed."
[[ ! -e /etc/kernel/uki.conf ]] || cmp -s "$here/uki.conf" /etc/kernel/uki.conf || stop "/etc/kernel/uki.conf already exists, nothing was changed."
grep -qE '^HOOKS=.* (tpm-initrd )?encrypt ' "$conf" || stop "unexpected HOOKS line in $conf, nothing was changed."

hooks_done() { grep -qE '^HOOKS=.* tpm-initrd encrypt tpm-leave-initrd ' "$conf"; }
# An older image without tpm-leave-initrd keeps a valid signature, and somebody
# may have a copy of it. A new key, enrolled below, makes the TPM refuse it.
if ! hooks_done || [[ ! -s $priv || ! -s $pub ]]; then
	for key in "$priv" "$pub"; do
		[[ ! -e $key ]] || mv "$key" "$key.old"
	done
	(umask 077; ukify genkey --pcr-private-key="$priv" --pcr-public-key="$pub")
fi
chmod 600 "$priv"; chmod 644 "$pub"
for hook in tpm-initrd tpm-leave-initrd; do
	install -Dm644 "$here/hook-$hook" "/etc/initcpio/hooks/$hook"
	install -Dm644 "$here/install-$hook" "/etc/initcpio/install/$hook"
done
install -Dm644 "$here/uki.conf" /etc/kernel/uki.conf
# Also upgrades a HOOKS line that has tpm-initrd alone.
if ! hooks_done; then
	[[ -e $conf.before-tpm ]] || cp "$conf" "$conf.before-tpm"
	sed -i '/^HOOKS=/{s/ tpm-initrd / /;s/ tpm-leave-initrd / /;s/ encrypt / tpm-initrd encrypt tpm-leave-initrd /}' "$conf"
fi

mkinitcpio -P
for uki in /boot/EFI/Linux/*.efi; do
	# The rebuild drops a Secure Boot signature unless a hook signs again.
	# An unsigned image has a Security Directory of size 0.
	objdump -p "$uki" | awk '/Security Directory/ && $4 !~ /^0+$/ { ok = 1 } END { exit !ok }' ||
		stop "$uki has no Secure Boot signature and will not start. Sign it BEFORE you reboot."
	objdump -h "$uki" | grep '\.pcrsig' >/dev/null || stop "$uki has no TPM signature. Keep using the passphrase."
done

echo
echo "Type the current disk passphrase to enroll the TPM:"
systemd-cryptenroll --wipe-slot=tpm2 --tpm2-device=auto --tpm2-pcrs=7 \
	--tpm2-public-key="$pub" --tpm2-public-key-pcrs=11 "$disk"
echo "Done: the disk unlocks by itself at the next boot."
