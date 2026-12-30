# Fingerprint and sudo

The reader is a LighTuning ETU906Axx-E, USB ID `1c7a:05d5`. Upstream libfprint did not list it when I checked on 30 December 2026. [My branch](https://github.com/dszczyt/libfprint-fmv-etu906axx-e/tree/feat/add-egismoc-1c7a-05d5) adds one line to the `egismoc` driver, on top of likeablob's work for the `05b1` model.

## Install

Build a package, so that pacman knows about the library. I first installed it with `ninja install`, and an update of `libfprint-tod` overwrote it a month later.

```bash
sudo pacman -S --needed base-devel git fprintd
cd pkgbuilds/libfprint-egismoc-1c7a05d5
makepkg -si
sudo systemctl restart fprintd.service
```

Pacman asks to replace `libfprint`. Accept.

The source of the driver is also in the `repos/libfprint-fmv-etu906axx-e` submodule.

## Enroll

```bash
fprintd-enroll -f right-index-finger
fprintd-verify
```

The second command prints `verify-match`.

### After a BIOS update

The reader stores the prints in its own chip. After my update to PAMB.2.6.76.376 it had lost them, and `fprintd` deleted its list. If `fprintd-list "$USER"` shows no finger, enroll again.

### Slow shutdown

`fprintd` can ignore the stop signal and hold the shutdown for 90 seconds. Create `/etc/systemd/system/fprintd.service.d/stop-timeout.conf`:

```ini
[Service]
TimeoutStopSec=5s
```

## Use the reader for authentication

Add this line at the top of `/etc/pam.d/polkit-1`, before the other `auth` lines. If the file does not exist, copy it from `/usr/lib/pam.d/`:

```
auth       sufficient   pam_fprintd.so
```

KDE dialogs and 1Password then accept your finger. For `sudo` in a terminal, add the same line to `/etc/pam.d/sudo`. Add it once: a duplicate makes `sudo` wait twice.

Keep a root shell open while you edit PAM files, and test `sudo` in another terminal before you close it.

## sudo through the KDE dialog

With [`fixes/sudo-dialog/`](../fixes/sudo-dialog/), `sudo` opens the KDE authentication dialog, which shows the command. Over SSH or on a text console, it falls back to the terminal prompt.

```bash
sudo fixes/sudo-dialog/install.sh
```

Run it from your desktop session. The script changes `/etc/pam.d/sudo` last, after it has proved that polkit asks for authentication, and saves the old file as `/root/pam-sudo.bak`.

- `Ctrl+C` closes the dialog. The terminal prompt may follow, and a second `Ctrl+C` leaves `sudo`.
- An abandoned `sudo` can count as two failed attempts. Arch locks an account for 10 minutes after three, so two abandoned prompts can lock you out. `faillock --user "$USER" --reset` clears the counter, and `deny` in `/etc/security/faillock.conf` raises the limit.
- The dialog shows the full command. If it exceeds 300 characters, `sudo` skips the dialog and asks in the terminal. Without a terminal it fails: put a long command in a script.
- When pacman creates `/etc/pam.d/sudo.pacnew`, keep the `pam_exec.so` line as you merge.

To go back:

```bash
pkexec cp /root/pam-sudo.bak /etc/pam.d/sudo
```
