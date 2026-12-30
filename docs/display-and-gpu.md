# Display and GPU

The Arc B390 uses the `xe` driver. Set the [kernel command line](kernel-and-boot.md#kernel-command-line) first. If the desktop freezes under load, read [Desktop stalls](desktop-stalls.md).

## Panel Self Refresh and Panel Replay

| Feature | Setting | Notes |
|---|---|---|
| PSR | default (on) | Saved 0.49 W on the CPU package on 7.1-rc7 |
| PSR2 selective fetch | default (on) | Logged cursor faults on 7.1-rc7. Commit `2777ec985227` in 7.3 fixes a matching bug |
| Panel Replay | off | Test it again on a new kernel by removing `xe.enable_panel_replay=0` for one boot |

## KWin and atomic mode setting

I set `KWIN_DRM_NO_AMS=1` in `/etc/environment.d/90-kwin-no-ams.conf`. On 7.2-rc2, atomic mode setting gave me 171 `atomic commit failed: Device or resource busy` errors in one day.

The workaround costs you overlay planes, triple buffering and color depths above 8 bits. Try without it on 7.3 or later. I have not removed it yet.

## Brightness control stops after a VT switch

Two bugs cause the same symptom. Start with this:

```bash
coredumpctl list | grep powerdevil
```

**If PowerDevil crashed**, you hit [ddcutil issue 596](https://github.com/rockowitz/ddcutil/issues/596). Create `~/.config/ddcutil/ddcutilrc`:

```ini
[libddcutil]
options : --disable-watch-displays
```

Then restart it:

```bash
systemctl --user restart plasma-powerdevil.service
```

**If it did not crash**, check for a stuck session with `loginctl`. The login manager starts the KDE wallet inside your session, the wallet outlives it, and logind keeps the session in the `closing` state. Polkit then refuses brightness and power profile changes.

Copy `/usr/lib/pam.d/plasmalogin` and `/usr/lib/pam.d/plasmalogin-autologin` to `/etc/pam.d/`, and remove `auto_start` from the `session` line of `pam_kwallet5.so` in both. D-Bus starts the wallet on demand instead.

## Hardware video decoding

```bash
sudo pacman -S --needed intel-media-driver libva-utils
vainfo
```

`vainfo` lists `VAEntrypointVLD` for H.264, HEVC, VP9 and AV1. In my test, Firefox 162 decoded H.264, VP9 and AV1 at 1080p60 on the GPU without extra settings.

## Framebuffer compression

`xe` used to print this at boot:

```
xe: Reducing the compressed framebuffer size. This may lead to less power savings
```

My journal shows the message for the last time on 12 August 2026. I don't know what removed it, and I have not checked whether the driver now compresses the full framebuffer. [DVMT and the BIOS](bios-dvmt.md) covers the memory limit behind it.
