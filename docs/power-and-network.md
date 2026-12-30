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

The battery is `BAT1`. Set the limit in KDE's power settings, or with `/etc/udev/rules.d/99-battery-threshold.rules`:

```
ACTION=="add", SUBSYSTEM=="power_supply", KERNEL=="BAT1", ATTR{charge_control_end_threshold}="90"
```

Check the value the firmware uses:

```bash
cat /sys/class/power_supply/BAT1/charge_control_end_threshold
```

On my laptop this rule is in place and the file still reads `100`. I have not found out why, so don't trust the rule without checking.

## Power profiles

Leave these to KDE. PowerDevil talks to `power-profiles-daemon`, which sets the platform profile through the `samsung_galaxybook` driver. The same driver exposes the keyboard backlight.

I removed my own energy performance bias file and platform profile rule. If you copied them from an earlier version of this guide, delete `/etc/tmpfiles.d/epb.conf` and `/etc/udev/rules.d/99-platform-profile.rules`.
