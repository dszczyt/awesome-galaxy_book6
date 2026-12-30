# Desktop stalls

Symptoms on kernels 7.3 and 7.4: switching virtual desktops takes seconds, the pointer freezes, and KWin logs `The main thread was hanging temporarily!`. CPU cores sit idle meanwhile. I counted 58 of those messages in one hour on 28 December 2026.

I traced the stalls to five causes. Four sit in the graphics stack and one in memory reclaim.

| Cause | Fix |
|---|---|
| `xe` asks for 2 MiB pages and compacts fragmented memory while every GPU client waits | `ttm_noreclaim` |
| A GPU client restores its evicted buffers while it holds the lock on the buffer it shares with KWin | `gpuvm_hotfix` |
| Creating or destroying a GPU queue makes KWin wait behind a slow client | `xe_queue_hotfix` |
| `xe` walks the page list of a fragmented framebuffer from the start for each of its 5000 pages | `xe_fbpin_hotfix` |
| `kswapd` gives up while gigabytes of file cache remain reclaimable | MGLRU off, plus `kswapd-watch` |

## Results

| Measurement | Before | After |
|---|---|---|
| Longest KWin computation per frame, fragmented framebuffer | 35 ms | 0.8 ms |
| Compositor wait while another client destroys a queue (test VM) | about 345 ms | 0 ms |
| `kswapd` stops | 3 in 17 minutes with MGLRU on | 0 in 34 hours with MGLRU off, sleep included |

The load differed between those `kswapd` periods, so read that row as strong evidence and not as proof. After the first three modules, memory pressure blocked the desktop for 0.7 s in total over about 5 hours of use. I still saw one short stall on 30 December, when a batch of test browsers started.

## Install

The modules replace kernel functions at run time. I reviewed them against 7.3 and 7.4 and tested them in a virtual machine on 7.3.11 and 7.4.0. DKMS refuses to build them for any other series, and for the 7.4 release candidates. `xe_queue_hotfix` and `xe_fbpin_hotfix` also refuse to load if the `xe` machine code differs from what I reviewed.

You need `dkms` and the headers of each kernel you boot:

```bash
sudo pacman -S --needed dkms linux-headers
sudo fixes/desktop-stall-fixes/install.sh
```

The modules load at the next boot. Turn MGLRU off with `/etc/tmpfiles.d/mglru-off.conf`:

```
w /sys/kernel/mm/lru_gen/enabled - - - - n
```

After a reboot:

```bash
lsmod | grep -E 'hotfix|noreclaim'
cat /sys/kernel/mm/lru_gen/enabled
```

Expect four modules, then `0x0000`.

## Watch them work

```bash
grep . /sys/module/xe_queue_hotfix/parameters/{waits,gave_up,longest_us}
grep . /sys/module/xe_fbpin_hotfix/parameters/{pins,longest_us}
journalctl -u kswapd-watch -g 'had stopped'
journalctl --user -g 'main thread was hanging'
```

If the desktop still stalls, look at memory first. Firefox, Chrome and a parallel Rust build together exceed 32 GB. I limit Cargo to four jobs in `~/.cargo/config.toml`:

```toml
[build]
jobs = 4
```

I also give the desktop more CPU weight than background work, in `~/.config/systemd/user/session.slice.d/cpu.conf`:

```ini
[Slice]
CPUWeight=500
```

## Remove

```bash
sudo /usr/local/lib/desktop-stall-fixes/uninstall.sh
```

## When to drop the fixes

Upstream commits `bdb1dfac34bd` and `d420ec95e4b8` solve the shared-buffer problem and target kernel 7.5. `gpuvm_hotfix` detects them and stays out. Kernel 7.5 also changes MGLRU, so try it again there: delete `mglru-off.conf`, reboot, and check the `kswapd-watch` log after a day. I know of no upstream fix for the other three causes.
