# neotales.linux.mounts

Parses Linux mount tables (`/proc/self/mountinfo`, `/proc/mounts`, and `/etc/fstab`) and resolves paths to the mount covering them.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/mounts --name neotales.linux.mounts
```

No FFI. The live layer reads `/proc/self/mountinfo` through `std.sys.Fs`; the parsers and the memory layer work on every platform.

## What you can do

**Read the live mount table on Linux.** `Mounts.Live` reads `/proc/self/mountinfo` via `std.sys.Fs` (provide `std.sys.Host` alongside). Off Linux it fails with `MountError.Unsupported`. 📂

```blood
provide { std.sys.Host, neotales.linux.mounts.Mounts.Live } {
    let entries = neotales.linux.mounts.list_mounts()?
    let boot = neotales.linux.mounts.find_mount("/boot/efi")?
}
```

**Parse mountinfo, `/proc/mounts`, and fstab text.** The parsers are pure Blood, so a saved snapshot parses the same way in tests on any OS. 🔎

```blood
pub fn parse_saved(mountinfo: str, proc_mounts: str, fstab: str) -> () fails { neotales.linux.mounts.MountError } {
    let from_info = neotales.linux.mounts.parse_mountinfo(mountinfo)?
    let from_proc = neotales.linux.mounts.parse_proc_mounts(proc_mounts)?
    let from_fstab = neotales.linux.mounts.parse_fstab(fstab)?
}
```

**Resolve a path to its covering mount.** `find_mount` picks the longest matching mount point, so `/boot/efi/file` resolves under `/boot/efi`, not `/boot`. Stacked mounts resolve to the last entry. 🧭

```blood
pub fn covering_fs(path: str) -> str needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    match neotales.linux.mounts.find_mount(path)? {
        .Some(entry) => entry.fs_type.clone(),
        .None => "",
    }
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
