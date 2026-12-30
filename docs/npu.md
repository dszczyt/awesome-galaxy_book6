# NPU

The kernel drives the NPU with `intel_vpu`, and `linux-firmware-intel` ships its firmware. Programs reach it through Intel's user-space driver and OpenVINO.

## Install

```bash
sudo pacman -S --needed linux-firmware-intel intel-npu-driver intel-npu-compiler level-zero-loader
sudo usermod -aG render "$USER"
```

The driver package gives `/dev/accel/accel0` to the `render` group. Log out and back in, then check:

```bash
ls -l /dev/accel/accel0
sudo dmesg | grep intel_vpu
```

Expect a line with `Firmware: intel/vpu/vpu_50xx_v1.bin`, then `Initialized intel_vpu`.

This counter grows while the NPU works:

```bash
cat /sys/class/accel/accel0/device/npu_busy_time_us
```

## MemPalace on the NPU

[MemPalace](https://github.com/MemPalace/mempalace) stores notes and finds them by meaning. It turns each text into a vector with a small model, MiniLM, and runs that model on the CPU by default. My add-on in [`fixes/mempalace-npu/`](../fixes/mempalace-npu/) moves it to the NPU.

I measured 320 short texts, twice, on 30 December 2026 with MemPalace 3.12.0 and OpenVINO 2026.4.1:

| Device | Texts per second |
|---|---|
| CPU | 68 and 74 |
| NPU | 372 and 329 |

The vectors match those of the CPU (cosine similarity of 0.999998 or more), so you keep your existing index.

### Install the add-on

Set `VENV` to the virtual environment that holds MemPalace. Mine is `~/.local/share/mempalace-venv`:

```bash
VENV=~/.local/share/mempalace-venv
"$VENV/bin/pip" install openvino
cp fixes/mempalace-npu/mempalace_npu.{py,pth} "$("$VENV/bin/python" -c 'import sysconfig; print(sysconfig.get_path("purelib"))')/"
```

In `~/.mempalace/config.json`, set:

```json
"embedding_device": "npu"
```

Restart MemPalace, then check which engine it picked:

```bash
"$VENV/bin/python" -c 'from mempalace import embedding as E; print(type(E.get_embedding_function().model).__name__)'
```

`_OpenVINOSession` means the NPU. `InferenceSession` means the CPU.

### Limits

- The first run compiles the model, which took about 12 seconds here. OpenVINO keeps the result in `~/.cache/mempalace/openvino`.
- The add-on replaces two internal functions of MemPalace. If an update renames them, MemPalace logs `mempalace_npu patch failed` and goes back to the CPU.
- Python loads the `.pth` file each time it starts in that environment. The add-on survives a MemPalace update, and you have to copy it again if you recreate the environment.
- It speeds up the vectors and nothing else. In November 2026, `mempalace mine` spent more than 7 minutes reading my database before it computed a single vector.
