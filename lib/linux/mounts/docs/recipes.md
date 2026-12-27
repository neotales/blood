# neotales.linux.mounts recipes

Provide `Mounts.Live` with `std.sys.Host` on Linux, or `Mounts.Memory(entries)` with a snapshot for tests on any platform. The free `*_in` helpers (`find_mount_in`, `is_mounted_in`, `find_by_fstype_in`, `find_by_source_in`) apply the same lookup rules to a pre-parsed entry list without providing the service.

## Parse a saved mountinfo snapshot

Mountinfo lines carry ids, a major:minor device field, optional tagged fields, a `-` separator, then filesystem type, source, and superblock options. Octal escapes such as `\040` for a space are decoded.

```blood
pub fn from_snapshot(text: str) -> Vec<neotales.linux.mounts.MountEntry> fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.parse_mountinfo(text)?
}
```

## Parse `/proc/mounts` and `/etc/fstab`

`/proc/mounts` entries have no ids (they read as `0`) and no root column (root reads as `/`). `FstabEntry` carries `source`, `mount_point`, `fs_type`, `options`, `dump`, and `pass`.

```blood
pub fn from_files(proc_text: str, fstab_text: str) -> () fails { neotales.linux.mounts.MountError } {
    let mounts = neotales.linux.mounts.parse_proc_mounts(proc_text)?
    let fstabs = neotales.linux.mounts.parse_fstab(fstab_text)?
}
```

## Find the mount covering a path

Paths are normalized first: repeated slashes, `.`, and `..` components fold, and trailing slashes are ignored. A NUL in the path fails with `MountError.Parse` at the service layer.

```blood
pub fn covering(path: str) -> Option<neotales.linux.mounts.MountEntry> needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.find_mount(path)?
}
```

## Check whether a path is itself a mount point

`is_mounted` is exact-match only: a path merely covered by a mount reports `false`.

```blood
pub fn exact(path: str) -> bool needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.is_mounted(path)?
}
```

## Filter by filesystem type or source

Filtering is exact matching, in entry order.

```blood
pub fn tmpfs_only() -> Vec<neotales.linux.mounts.MountEntry> needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.find_by_fstype("tmpfs")?
}

pub fn by_device() -> Vec<neotales.linux.mounts.MountEntry> needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.find_by_source("/dev/sda1")?
}
```

## Look up entries without providing the service

Pass a parsed entry list to the `*_in` helpers. `unescape_octal` decodes kernel octal escapes directly.

```blood
pub fn pure_lookup(entries: Vec<neotales.linux.mounts.MountEntry>, path: str) -> Option<neotales.linux.mounts.MountEntry> {
    neotales.linux.mounts.find_mount_in(entries, path)?
}
```

## Check mount options on an entry

`has_option` tests the per-mount options, and `is_read_only` reports whether the mount is read-only.

```blood
pub fn read_only(entry: neotales.linux.mounts.MountEntry) -> bool {
    entry.is_read_only() && entry.has_option("nosuid")
}
```
