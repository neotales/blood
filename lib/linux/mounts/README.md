# neotales.linux.mounts

Parse Linux mount tables and inspect entries through a mockable Blood service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/mounts --name neotales.linux.mounts
```

No FFI; the live layer uses std.sys.Fs.

## What you can do

- 📂 Read live mount information on Linux.
- 🔎 Parse mountinfo, /proc/mounts, and fstab or query memory entries.

## Example

```blood
pub fn covering_fs(path: str) -> str needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    match neotales.linux.mounts.Mounts.find_mount(path)? {
        .Some(entry) => entry.fs_type.clone(),
        .None => "",
    }
}
```

`find_mount` selects the longest matching mount point. Provide `Mounts.Live` with `std.sys.Host` on Linux; other platforms report `MountError.Unsupported`. `Mounts.Memory` provides deterministic lookup semantics for tests.

## Licence

Licensed under [MIT](../../../LICENSE.md).
