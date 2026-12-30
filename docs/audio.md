# Audio

The laptop has four Cirrus Logic CS35L57 amplifiers on SoundWire: two woofers and two tweeters. They need a DSP firmware and one tuning file each.

## Install

```bash
sudo pacman -S --needed linux-firmware-cirrus sof-firmware
```

`linux-firmware-cirrus` contains the files for this laptop, whose subsystem ID is `144dc1de`. You should no longer need to copy them from Windows. I have not tested the packaged tuning yet.

After a reboot:

```bash
sudo dmesg | grep -iE 'cs35l56.*(calibration|firmware|misc)'
```

Expect `Calibration applied` four times and no `FIRMWARE_MISSING`.

## Remove files copied from Windows

Earlier versions of this guide had you copy firmware from the Windows partition into `/lib/firmware/cirrus`. The kernel looks for uncompressed files first, so those copies hide the packaged ones. Mine date from 11 December 2025, and the package ships a tuning from 24 December 2025.

List the files that no package owns:

```bash
for f in /usr/lib/firmware/cirrus/cs35l57-b2-dsp1-misc-144dc1de*; do pacman -Qqo "$f" >/dev/null 2>&1 || echo "$f"; done
```

Move them away, keep them until you have checked the sound, and reboot:

```bash
sudo mkdir -p /root/cs35l57-windows
sudo mv /usr/lib/firmware/cirrus/cs35l57-b2-dsp1-misc-144dc1de*.{bin,wmfw} /root/cs35l57-windows/
```

The packaged files end in `.zst`, so the second command leaves them alone. Put your copies back if the sound gets worse.
