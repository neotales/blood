# neotales.ospm.linux

Linux package-manager CLI backends for apt, pacman, dnf, yum, apk, zypper, and flatpak, built as validated argv vectors with no shell involved.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/linux --name neotales.ospm.linux
```

Depends on `neotales.ospm.core` (shared types and `OspmError`) and `neotales.exec` (command construction and `which` probes). Every failure surfaces as a sanitized `OspmError`. The seven backends are `Apt`, `Pacman`, `Dnf`, `Yum`, `Apk`, `Zypper`, and `Flatpak`.

## What you can do

**Install a pinned package with apt.** 📦 Elevation builds `sudo -n -- apt-get install -y -- curl=8.5.0-1`. No shell parses the arguments.

```blood
pub fn install_curl_elevated() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0-1"))?
    let opts = neotales.ospm.core.InstallOptions { allow_elevated: true }
    neotales.ospm.linux.Apt.install(pkg, opts)?
}
```

**List installed packages with pacman.** 🐧 `Pacman.list()` runs `pacman -Q` and parses each `name version` line.

```blood
pub fn arch_packages() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Pacman.list()?
}
```

**Search any backend the same way.** `search` returns `Vec<SearchEntry>`; `Apt.search_command` builds an `apt-cache` command (listings for apt come from `dpkg-query`). 🔍

```blood
pub fn find_tools() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Apt.search("ripgrep")?
}
```

**Refresh or update per backend.** `update` follows each tool: `apt-get update` and `dnf makecache` refresh the index, while `pacman -Syu` also upgrades every installed package. ✨

```blood
pub fn refresh() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Apt.update(neotales.ospm.core.InstallOptions.new())?
}
```

See the [recipes](docs/recipes.md) for per-backend install, remove, list, search, and parse patterns, and the [reference](docs/reference.md) for programs and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
