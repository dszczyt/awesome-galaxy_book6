# CPU cores

The Core Ultra X7 358H has three kinds of cores and no hyper-threading:

| CPUs | Cores | Top speed | Shares the 18 MB L3 cache |
|---|---|---|---|
| 0-3 | 4 performance (P) | 4.7 to 4.8 GHz | yes |
| 4-11 | 8 efficient (E) | 3.7 GHz | yes |
| 12-15 | 4 low-power (LP-E) | 3.3 GHz | **no** |

An LP-E core has the 4 MB L2 cache of its cluster, then main memory. I keep the desktop and my applications off those cores, and background work off the P cores.

Check the layout on your machine:

```bash
lscpu -e=CPU,CORE,CACHE,MAXMHZ
```

The last field of the `CACHE` column is the L3 cache. CPUs 12 to 15 have none.

## Split the work between the cores

KDE and systemd sort your programs into three slices. Give each one its own cores:

| Slice | Content | CPUs | Weight |
|---|---|---|---|
| `session.slice` | KWin, Plasma, PipeWire | 0-11 | 500 |
| `app.slice` | Your applications | 0-11 | 100 (default) |
| `background.slice` | File indexing, daemons | 4-15 | 20 |

By default, your user session may not assign CPUs. Allow it in `/etc/systemd/system/user@.service.d/delegate.conf`:

```ini
[Service]
Delegate=cpu cpuset io memory pids
```

Create `~/.config/systemd/user/session.slice.d/cpus.conf`, and the same file in `app.slice.d`:

```ini
[Slice]
AllowedCPUs=0-11
```

Create `~/.config/systemd/user/background.slice.d/cpus.conf`:

```ini
[Slice]
AllowedCPUs=4-15
CPUWeight=20
```

[Desktop stalls](desktop-stalls.md#watch-them-work) covers the weight of `session.slice`. Reboot, then check:

```bash
cd /sys/fs/cgroup/user.slice/user-$UID.slice/user@$UID.service
grep . {session,app,background}.slice/cpuset.cpus.effective
```

Expect `0-11`, `0-11` and `4-15`.

To send one of your own services to the background cores, add `Slice=background.slice` to its `[Service]` section.

The split has a cost: a build started from a terminal runs in `app.slice` and uses 12 cores out of 16. I have not benchmarked the desktop with and without the split.
