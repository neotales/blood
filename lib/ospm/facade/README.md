# neotales.ospm

Selects and dispatches to system and language package managers through one `Manager` type.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/facade --name neotales.ospm
```

This package depends on `neotales.ospm.core` and re-exports the backends in `neotales.ospm.linux`, `neotales.ospm.unix`, `neotales.ospm.windows`, and `neotales.ospm.lang_tools`, plus `neotales.exec` for command construction.

## What you can do

**Detect what the host offers.** 📦 `detect_all` probes the current host family for system managers, then appends every available language tool. `detect_system_managers_on(os)` and `detect_primary_system_manager_on(os)` take an explicit `HostOs` so tests can simulate another platform.

```blood
pub fn primary() -> Option<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_primary_system_manager()
}
```

**Install through one call.** The facade builds the backend argv (never a shell) in `install_command`, and runs it in `install`.

```blood
pub fn install_curl() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
    neotales.ospm.Manager.Apt.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

**List and search results in shared types.** `list` returns `Vec<InstalledPackage>` and `search` returns `Vec<SearchEntry>` from `neotales.ospm.core`, whichever backend produced them. 🐧

```blood
pub fn find_curl() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Apt.search("curl")?
}
```

**Check capabilities before calling.** `supports_search` and `supports_update` are true for exactly the 15 system managers. Language-tool arms fail with `OspmError.NotAvailable`. `update_behavior` distinguishes a catalogue refresh (`RefreshSources`) from a bulk upgrade (`FullUpgrade`: `Pacman`, `Chocolatey`, `Scoop` only) and `Unsupported`. ✨

```blood
assert neotales.ospm.Manager.Pacman.update_behavior() == .FullUpgrade
assert !neotales.ospm.Manager.Cargo.supports_update()
assert neotales.ospm.Manager.Apt.supports_search()
```

See the [recipes](docs/recipes.md) for detection, install, remove, and capability patterns, and the [reference](docs/reference.md) for all 32 managers and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
