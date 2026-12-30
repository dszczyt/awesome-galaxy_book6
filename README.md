# Samsung Galaxy Book6 Pro on Arch Linux

I run Arch Linux on a 16" Galaxy Book6 Pro and keep my working setup here: guides, kernel module fixes, install scripts and the two driver repositories I depend on.

| | |
|---|---|
| Model | NP960XJG, Intel Core Ultra X7 358H (Panther Lake), Arc B390, 32 GB LPDDR5X, 1 TB Samsung NVMe |
| BIOS | PAMB.2.6.76.376 (August 2026) |
| System | Arch Linux, systemd-boot with unified kernel images, Btrfs on LUKS2, KDE Plasma 6.8 on Wayland |
| Kernels | `linux` 7.3.11 and `linux-mainline` 7.4 |
| Last review | 30 December 2026 |

## What works

| Hardware | State | Guide |
|---|---|---|
| Deep idle states (C10) | Works since kernel 7.1 | [Kernel and boot](docs/kernel-and-boot.md) |
| P, E and LP-E cores | Desktop kept off the four cores without L3 cache | [CPU cores](docs/cpu-cores.md) |
| NPU | Works, and runs the MemPalace embeddings | [NPU](docs/npu.md) |
| Disk unlock by TPM | Experimental. Needs Secure Boot: read the warning first | [Kernel and boot](docs/kernel-and-boot.md#unlock-the-disk-with-the-tpm) |
| Display, PSR, hardware video decoding | Works with Panel Replay off | [Display and GPU](docs/display-and-gpu.md) |
| Smooth desktop under memory pressure | Needs four out-of-tree kernel modules on 7.3 and 7.4 | [Desktop stalls](docs/desktop-stalls.md) |
| Front camera | Needs out-of-tree drivers. The public ones build on 7.3 and fail on 7.4 | [Camera](docs/camera.md) |
| Fingerprint reader | Needs a patched libfprint | [Fingerprint and sudo](docs/fingerprint.md) |
| Speakers | Work. `linux-firmware-cirrus` now ships the firmware, and I still run the Windows copy | [Audio](docs/audio.md) |
| Battery | Charge limit at 90% | [Power and network](docs/power-and-network.md#battery-charge-limit) |
| Wi-Fi | Works, with tuning | [Power and network](docs/power-and-network.md) |
| Zram, swap, Btrfs snapshots | Work, with tuning | [Memory and storage](docs/memory-and-storage.md) |
| Full framebuffer compression | Blocked: Samsung locks the BIOS setting | [DVMT and the BIOS](docs/bios-dvmt.md) |

## Set up a new machine

1. Install kernel 7.1 or later and set the [kernel command line](docs/kernel-and-boot.md#kernel-command-line).
2. Apply the [memory settings](docs/memory-and-storage.md).
3. Install the [desktop stall fixes](docs/desktop-stalls.md) if you run kernel 7.3 or 7.4.
4. Add the [camera](docs/camera.md) (kernel 7.3 only) and [fingerprint](docs/fingerprint.md) drivers.
5. Limit the [battery charge to 90%](docs/power-and-network.md#battery-charge-limit).
6. Pick what you want from [CPU cores](docs/cpu-cores.md), [NPU](docs/npu.md) and [power and network](docs/power-and-network.md).

## Repository layout

| Path | Content |
|---|---|
| [`docs/`](docs/) | The guides |
| [`fixes/desktop-stall-fixes/`](fixes/desktop-stall-fixes/) | DKMS modules for `xe` and TTM, plus a `kswapd` watcher |
| [`fixes/tpm-unlock/`](fixes/tpm-unlock/) | Signed TPM policy for unified kernel images with a busybox initramfs |
| [`fixes/sudo-dialog/`](fixes/sudo-dialog/) | `sudo` through the KDE authentication dialog |
| [`fixes/wifi-psd/`](fixes/wifi-psd/) | Adaptive Wi-Fi power saving |
| [`fixes/mempalace-npu/`](fixes/mempalace-npu/) | MemPalace add-on that computes embeddings on the NPU |
| [`pkgbuilds/`](pkgbuilds/) | Arch package for the patched libfprint |
| [`repos/sc200pc-linux`](https://github.com/Jabbslad/sc200pc-linux) | Submodule: camera drivers by Jabbslad |
| [`repos/libfprint-fmv-etu906axx-e`](https://github.com/dszczyt/libfprint-fmv-etu906axx-e) | Submodule: my libfprint branch with this fingerprint reader |
| [`write_dvmt.py`](write_dvmt.py) | BIOS variable patcher. The firmware rejects the write, see [the guide](docs/bios-dvmt.md) |

Clone with the submodules:

```bash
git clone --recurse-submodules https://github.com/dszczyt/awesome-galaxy_book6
```

The scripts change boot images, PAM and kernel modules. Read them before you run them, and keep a live USB stick at hand.
