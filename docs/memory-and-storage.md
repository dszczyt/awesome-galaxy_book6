# Memory and storage

## Zram and swap

Install `zram-generator` and create `/etc/systemd/zram-generator.conf`:

```ini
[zram0]
compression-algorithm = zstd
zram-size = ram
```

Zram filled up twice in December 2026 and the kernel killed a program each time. I added a 16 GB swap file with a lower priority, so the SSD takes over when zram is full.

Put the file in its own subvolume. Btrfs cannot snapshot a subvolume that holds an active swap file, and Snapper would fail on it.

```bash
sudo mount -o subvol=/ /dev/mapper/root /mnt
sudo btrfs subvolume create /mnt/@swap
sudo btrfs filesystem mkswapfile --size 16g /mnt/@swap/swapfile
sudo umount /mnt
sudo mkdir -p /swap
```

Add both lines to `/etc/fstab`:

```
UUID=<btrfs-uuid>  /swap  btrfs  rw,noatime,ssd,space_cache=v2,subvol=/@swap  0 0
/swap/swapfile     none   swap   defaults,pri=0  0 0
```

```bash
sudo systemctl daemon-reload
sudo mount /swap
sudo swapon -a
swapon --show
```

`/dev/zram0` has priority 100 and the file has priority 0.

## Kernel memory settings

Create `/etc/sysctl.d/99-memory.conf`:

```ini
vm.swappiness = 60
vm.page-cluster = 0
vm.vfs_cache_pressure = 50
vm.dirty_ratio = 10
vm.dirty_background_ratio = 5
vm.compaction_proactiveness = 20
vm.watermark_boost_factor = 0
vm.watermark_scale_factor = 125
vm.min_free_kbytes = 524288
```

```bash
sudo sysctl --system
```

Two of these reverse my earlier advice:

- `vm.compaction_proactiveness`: I had set it to 0. The GPU driver needs large free blocks, so I restored the default of 20.
- `vm.swappiness`: I tried 10, then 180. At 180 the kernel kept 12 to 14 GB of file cache and pushed Firefox into zram. I settled on 60.

Files in `/etc/sysctl.d` load in name order and the last one wins. Keep each setting in one file.

## Cap the heaviest programs

A browser tab that leaks can fill the memory and freeze the desktop. I give Firefox a hard limit, in `~/.config/systemd/user/app-firefox@.service.d/memory.conf`:

```ini
[Service]
MemoryMax=14G
```

At the limit, the kernel kills a process of that program, often a tab, and the desktop keeps running. The same `[Scope]` setting works for programs that KDE starts in a scope: I cap Claude Desktop at 18 GB in `~/.config/systemd/user/app-com.anthropic.Claude-.scope.d/memory.conf`.

Don't add `MemoryHigh` or `MemorySwapMax`. With a swap limit, `kswapd` kept retrying pages it could no longer swap out: I counted 11 million failures on 20 December 2026.

Apply the change with `systemctl --user daemon-reload`, then restart the program.

## Transparent huge pages

Create `/etc/tmpfiles.d/thp.conf`:

```
w /sys/kernel/mm/transparent_hugepage/enabled - - - - madvise
w /sys/kernel/mm/transparent_hugepage/defrag  - - - - defer+madvise
```

## NVMe

Create `/etc/udev/rules.d/60-nvme-scheduler.rules`:

```
ACTION=="add|change", KERNEL=="nvme[0-9]*", ATTR{queue/scheduler}="mq-deadline"
```

```bash
sudo udevadm control --reload
sudo udevadm trigger --action=change --subsystem-match=block
cat /sys/block/nvme0n1/queue/scheduler
sudo systemctl enable --now fstrim.timer
```

The `cat` command prints `[mq-deadline]` in brackets.

## Btrfs mount options

I mount `@` and `@home` with:

```
rw,noatime,compress=zstd:3,ssd,space_cache=v2,autodefrag
```

`autodefrag` helps files with many small writes, such as browser databases, and adds writes of its own. I have not measured the balance.

## Snapshots that fill the disk

My disk hit 100% several times because Snapper snapshots kept every old version of my build caches. Do three things:

1. Turn directories with heavy churn into subvolumes, so snapshots skip them: `~/.cache`, `/tmp` if it lives on disk, `/var/lib/containerd`.
2. Take fewer snapshots. I run `snapper-timeline.timer` once a day, with `TIMELINE_LIMIT_HOURLY=0` and 1 to 3 daily snapshots.
3. Add `.snapshots` to `PRUNENAMES` in `/etc/updatedb.conf`. My `plocate` database had grown to 9.4 GB by indexing each snapshot.

Deleting files frees nothing while a snapshot still holds them. Delete snapshots with `snapper delete`, and use `btdu` to see what fills the disk.
