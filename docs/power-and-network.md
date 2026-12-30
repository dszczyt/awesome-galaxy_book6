# Power and network

## Adaptive Wi-Fi power saving

Wi-Fi power saving helps the battery and hurts latency. On 2.4 GHz with power saving on, I measured 25 to 60 ms to my router with spikes above 100 ms. On 5 GHz with it off, about 5 ms.

`wifi-psd` turns power saving off during a game or sustained traffic, and back on after 60 quiet seconds.

Set the default to on in `/etc/NetworkManager/conf.d/wifi-powersave.conf`:

```ini
[connection]
wifi.powersave=3
```

Install the daemon. It needs the `iw` package:

```bash
sudo pacman -S --needed iw
sudo install -m 755 fixes/wifi-psd/wifi-psd /usr/local/bin/wifi-psd
sudo install -m 644 fixes/wifi-psd/wifi-psd.service /etc/systemd/system/wifi-psd.service
sudo systemctl daemon-reload
sudo systemctl enable --now wifi-psd.service
journalctl -u wifi-psd -f
```

The service expects an interface named `wlan0`. Run `sudo systemctl edit wifi-psd` to change `IFACE` or a threshold.

For games, install `gamemode`, copy [`gamemode.ini`](../fixes/wifi-psd/gamemode.ini) to `~/.config/`, and start the game with `gamemoderun`.

## TCP settings

Create `/etc/modules-load.d/bbr.conf`:

```
tcp_bbr
sch_cake
```

Create `/etc/sysctl.d/99-network.conf`:

```ini
net.core.default_qdisc = cake
net.ipv4.tcp_congestion_control = bbr
```

## PCI power management

Create `/etc/udev/rules.d/99-pci-powersave.rules`:

```
SUBSYSTEM=="pci", ATTR{power/control}="auto"
```

## Battery charge limit

I stop the charge at 90% to spare the battery, `BAT1`. Set the limit now:

```bash
echo 90 | sudo tee /sys/class/power_supply/BAT1/charge_control_end_threshold
```

The firmware remembers the value across reboots. I found it back at 100 after a BIOS update, the most likely cause, so I also set it at boot, in `/etc/udev/rules.d/99-battery-threshold.rules`:

```
ACTION=="bind", DRIVER=="samsung-galaxybook", ATTR{[power_supply/BAT1]charge_control_end_threshold}="90"
```

If you copied my earlier rule, which started with `ACTION=="add", SUBSYSTEM=="power_supply"`, replace it. It ran before the `samsung-galaxybook` driver had created the file, and udev logged `Could not chase sysfs attribute`.

I installed the new rule on 30 December 2026 and have not rebooted since. To test it, set another value, reboot and read it back:

```bash
echo 95 | sudo tee /sys/class/power_supply/BAT1/charge_control_end_threshold
```

```bash
cat /sys/class/power_supply/BAT1/charge_control_end_threshold
```

`90` means that the rule works. `95` means that udev did not apply it.

## Power profiles

Leave these to KDE. PowerDevil talks to `power-profiles-daemon`, which sets the platform profile through the `samsung_galaxybook` driver. The same driver exposes the keyboard backlight.

I removed my own energy performance bias file and platform profile rule. If you copied them from an earlier version of this guide, delete `/etc/tmpfiles.d/epb.conf` and `/etc/udev/rules.d/99-platform-profile.rules`.
