# Front camera

The camera is a Samsung SC200PC sensor (ACPI ID `SSLC2000`) on Intel's IPU7. Mainline Linux has no driver for it. [Jabbslad's sc200pc-linux](https://github.com/Jabbslad/sc200pc-linux), included here as a submodule, provides three packages:

| Package | Role |
|---|---|
| `ipu-bridge-sslc2000-dkms` | Teaches the kernel's IPU bridge about the sensor |
| `sc200pc-dkms` | Sensor driver |
| `galaxybook6pro-camera` | libcamera tuning file, WirePlumber rule and a diagnostic tool |

The camera runs on the stock Arch `libcamera`. Applications reach it through PipeWire.

## Install on kernel 7.3

```bash
git submodule update --init repos/sc200pc-linux
bash repos/sc200pc-linux/install.sh
```

Read the script first. It installs `paru` if you have no AUR helper, and removes older camera packages that conflict.

Reboot, then check:

```bash
sc200pc-libcamera-check
cam -l
```

## Kernel 7.4

Version 0.9.0 in the submodule fails to compile on 7.4, because the kernel changed two V4L2 callbacks (`get_fmt` and `get_selection` take one more argument). `ipu-bridge-sslc2000-dkms` still builds.

Kernel 7.4 also hands the camera to `intel_ipu6` by default. Create `/etc/modprobe.d/ipu7.conf` to keep the IPU7 driver:

```
options intel_ipu6 force_no_probe_ipu7=1
options intel_ipu7 force_probe=1
```

I run a patched branch on 7.4. It is not public yet. Compared with the submodule, it:

- builds on 7.3 and 7.4
- programs the sensor's real gain steps and uses the full exposure range, at a steady 30 fps
- fixes a deadlock when an application changes the vertical blanking
- adds a user service that reduces noise, brightens a dark subject, and offers 1080p, 720p, 540p and 360p at 30 or 15 fps

Until I publish it, use kernel 7.3 for the camera.

## Windows driver files

You don't need the Windows driver. Intel's tuning files are proprietary, so this repository does not include them.
