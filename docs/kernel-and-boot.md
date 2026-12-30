# Kernel and boot

## Kernel command line

Add these options to `/etc/kernel/cmdline`:

```
xe.enable_panel_replay=0 xe.enable_sagv=1 nmi_watchdog=1 efi_pstore.pstore_disable=0
```

| Option | Why |
|---|---|
| `xe.enable_panel_replay=0` | On 7.1-rc7, Panel Replay logged 1304 PSR idle timeouts in one boot and broke the display. I found no fix for it up to 7.3-rc5. |
| `xe.enable_sagv=1` | Lets the memory controller drop its voltage and frequency. Experimental: the kernel marks itself tainted. |
| `nmi_watchdog=1` | Detects hard lockups. |
| `efi_pstore.pstore_disable=0` | Saves the crash log in EFI variables. Arch disables this by default. |

Rebuild the boot images, then reboot:

```bash
sudo mkinitcpio -P
```

Confirm that `xe` read its options:

```bash
sudo dmesg | grep 'Setting dangerous option'
```

You should see one line for `enable_panel_replay` and one for `enable_sagv`.

### Options you can drop

- `fred=on`: kernel 7.1 enables FRED by default.
- `xe.enable_psr=0` and `xe.enable_psr2_sel_fetch=0`: I run both features again on 7.3 and 7.4.
- `nmi_watchdog=0 nowatchdog`: this saves a little power, and leaves you without a trace after a hard freeze. I chose the trace.

## Crash logs

After a VT switch froze the whole machine with nothing in the journal, I set the kernel to panic on a hard lockup and reboot. Create `/etc/sysctl.d/99-hardlockup-panic.conf`:

```ini
kernel.hardlockup_panic = 1
kernel.panic = 15
```

With `efi_pstore` enabled, look for the saved log after an unexpected reboot:

```bash
sudo ls /sys/fs/pstore /var/lib/systemd/pstore
```

I have not had a lockup since, so I have not seen this capture a real crash.

## Idle states

Kernel 7.1 added the Panther Lake table to `intel_idle`. Kernel 7.0 falls back to ACPI and never reaches C10.

```bash
cat /sys/devices/system/cpu/cpuidle/current_driver
cat /sys/devices/system/cpu/cpu0/cpuidle/state*/name
```

Expect `intel_idle`, then `POLL C1 C1E C6S C10`.

I measured these figures on 10 June 2026 and have not repeated them on newer kernels:

| | 7.0 | 7.1-rc7 | 7.1-rc7 with PSR |
|---|---|---|---|
| CPU package at idle (RAPL) | not measured | 1.90 W | 1.41 W |
| Whole system on battery | about 7.55 W | not measured | 6.97 W |

## CPU scheduler

I went back to EEVDF, the kernel default, on 29 December 2026. I used to run `scx_lavd`. My stalls came from memory and GPU locks, which a CPU scheduler cannot fix, and I wanted fewer moving parts. I have no benchmark that compares the two on this laptop.

```bash
sudo systemctl disable --now scx_loader.service
cat /sys/kernel/sched_ext/state
```

The second command prints `disabled`.

## Unlock the disk with the TPM

A TPM key bound to one kernel image stops working at the next kernel update. The script in [`fixes/tpm-unlock/`](../fixes/tpm-unlock/) signs each boot image with a key stored on your encrypted disk, and the TPM accepts any image with a valid signature (PCR 11).

> [!WARNING]
> PCR 11 alone does not protect you. Without Secure Boot, someone who holds your laptop can edit the kernel command line in the boot menu, or boot their own loader, and the TPM may still release the disk key. `systemd-stub` measures an edited command line into PCR 12, which this policy ignores.
>
> Before you run the script, enable Secure Boot with your own keys and set `editor no` in `/boot/loader/loader.conf`. The script stops if Secure Boot is off, and binds the disk key to the Secure Boot state (PCR 7).

The script rebuilds your boot images, and a rebuild drops their Secure Boot signature. Install a hook that signs after each build: the `sbctl` package ships one for `mkinitcpio`. If an image comes out unsigned, the script stops and tells you to sign it before you reboot.

Two hooks surround `encrypt`. `tpm-initrd` opens the window in which the TPM releases the key, and `tpm-leave-initrd` closes it before the root partition is mounted. Without the second one, someone could swap your root partition for their own and ask the TPM for your key from there. If the second hook cannot lock the TPM, it powers the laptop off.

Each run creates a new signing key, so the TPM refuses the boot images you built before. If you used an earlier version without the second hook, run the script again. It keeps the previous key as `.old`: delete both `.old` files once the new images start.

Treat the PCR 7 binding and the second hook as experimental: I have not run them end to end. Keep a live USB stick at hand. The PCR 11 signature survives kernel updates. PCR 7 changes when you update the Secure Boot keys: type your passphrase, then run the script again.

Requirements:

- unified kernel images built by `mkinitcpio` with `ukify`, and no `/etc/kernel/uki.conf` of your own (the script stops if it finds one)
- the busybox `encrypt` hook, with `cryptdevice=PARTUUID=...` on the command line
- the TPM libraries in `/etc/mkinitcpio.conf`:

```bash
BINARIES=(/usr/lib/cryptsetup/libcryptsetup-token-systemd-tpm2.so /usr/lib/libtss2-esys.so.0 /usr/lib/libtss2-rc.so.0 /usr/lib/libtss2-mu.so.0 /usr/lib/libtss2-tcti-device.so.0)
```

Run the script. It asks for your disk passphrase once, and replaces any TPM key already enrolled on the disk:

```bash
sudo fixes/tpm-unlock/install.sh
```

Your passphrase and recovery key keep working. If you reset the TPM, type the passphrase and run the script again.

`/etc/systemd/tpm2-pcr-private-key.pem` can sign a boot image that opens your disk. Keep it out of backups you do not encrypt.

### Failed TPM units with systemd 263

systemd 263 expects a systemd-based initramfs and reports three failed units with the busybox one. These drop-ins skip them:

| File in `/etc/systemd/system/` | Line under `[Unit]` |
|---|---|
| `systemd-tpm2-setup-early.service.d/nvpcr.conf` | `ConditionPathExists=/etc/initrd-release` |
| `systemd-pcrproduct.service.d/nvpcr.conf` | `ConditionDirectoryNotEmpty=/run/systemd/nvpcr` |
| `systemd-pcrlogin@.service.d/nvpcr.conf` | `ConditionDirectoryNotEmpty=/run/systemd/nvpcr` |

## Firmware updates

`fwupd` handles some devices:

```bash
sudo fwupdmgr refresh
sudo fwupdmgr get-updates
```

It offered no BIOS update for this model. I went from PAMB.1.5.74.371 to PAMB.2.6.76.376 on 29 December 2026, and `fwupd` never listed the new version. Keep a Windows partition if you want Samsung's updates.

After a BIOS update, [enroll your fingerprints again](fingerprint.md#after-a-bios-update).
