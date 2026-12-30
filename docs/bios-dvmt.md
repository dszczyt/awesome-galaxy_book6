# DVMT and the BIOS

**Samsung's firmware blocks this change. I tried three methods and each one failed.** I ran these tests in June 2026 on BIOS PAMB.1.5.74.371 and have not repeated them on PAMB.2.6.76.376.

## Goal

The BIOS reserves 64 MB for the GPU (DVMT Pre-Allocated) and hides the option. At 2880x1800, `xe` wanted more for framebuffer compression and printed:

```
xe: Reducing the compressed framebuffer size. This may lead to less power savings
```

A smaller compressed buffer means more memory traffic and a little more power. The GPU works in full otherwise. The message stopped appearing in August 2026, see [Display and GPU](display-and-gpu.md#framebuffer-compression).

## Where the setting lives

I read the flash with `flashrom -p internal -r bios.bin` and extracted the UEFI modules with `uefiextract`.

| Item | Value |
|---|---|
| Variable | `SaSetup` |
| GUID | `72C5E28C-7783-43A1-8767-FAD73FCCAFA4` |
| Offset | `0x05` |
| Current value | `0x02` (64 MB) |
| Target value | `0x04` (128 MB) |
| Accepted range | 0 to 7 |

The flash holds a chain of four NVAR entries for `SaSetup`. The BIOS reads the last one, whose `next` field is `0xffffff`.

## What I tried

**1. Writing the flash from Linux.** [`write_dvmt.py`](../write_dvmt.py) finds the active entry at run time, checks its structure and patches one byte. Without `--write` it changes nothing. It needs CHIPSEC.

```bash
sudo python3 write_dvmt.py
```

With `--write`, the erase call fails with `errno 5 (EIO)`: the BIOS protects its flash region and locks the protection registers.

**2. RU.efi.** The tool exits as soon as it starts on Panther Lake.

**3. `setup_var.efi` 0.3.1 from the UEFI shell.** It reads the variable and cannot write it:

```
SaSetup:0x5=0x02
Error while setting content of variable SaSetup: WRITE_PROTECTED
```

The firmware locks the variable before the UEFI shell starts.

## Why

Samsung's update file starts with `_AMIPFAT` and mentions `BIOS_GUARD_FLASH_CONFIGURATION`. With Intel BIOS Guard, the flash accepts updates signed by the manufacturer and nothing else.

| Layer | Protection | Blocks |
|---|---|---|
| UEFI variable | `VariableLock` during DXE | `setup_var.efi` |
| SPI flash | Intel BIOS Guard | `write_dvmt.py` |
| Boot integrity | Intel Boot Guard (probable) | An external flash programmer |

Don't try an external programmer: if Boot Guard is active, a modified image leaves you with a laptop that does not start. A BIOS update from Samsung is the one realistic way to get this option.
