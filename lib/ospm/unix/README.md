# neotales.ospm.unix

Builds and runs package-manager commands for macOS and BSD systems using validated package references.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/unix --name neotales.ospm.unix
```

Depends on `neotales.ospm.core` (shared types and `OspmError`) and `neotales.exec`. The five backends are `Brew` and `MacPorts` for macOS, `FreeBsdPkg` and `FreeBsdPorts` for FreeBSD, and `Pkgin` for NetBSD. Constant `DEFAULT_TIMEOUT_MS` is 300000.

## What you can do

**Install a FreeBSD port.** 📦 Commands use argv vectors, not a shell. Ports names keep their `category/name` shape and pass `PackageName` validation.

```blood
pub fn install_ripgrep() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("sysutils/ripgrep")?
    let package = neotales.ospm.core.PackageRef.new(name)
    let options = neotales.ospm.core.InstallOptions { allow_elevated: true }
    neotales.ospm.unix.FreeBsdPorts.install(package, options)?
}
```

**Use Homebrew on macOS.** 🍺 `Brew` covers install, remove, list, search, and update through the same shared types as the Linux backends.

```blood
pub fn brew_packages() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.Brew.list()?
}
```

**Self-update MacPorts first.** `MacPorts.selfupdate` is separate from `update`: selfupdate updates the ports tree tooling, while the shared `update` shape refreshes what the backend defines. ✨

```blood
pub fn refresh_ports() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.MacPorts.update(neotales.ospm.core.InstallOptions.new())?
}
```

FreeBSD package managers that cannot pin versions reject versioned install requests instead of silently installing the latest release.

See the [recipes](docs/recipes.md) for per-backend patterns and the [reference](docs/reference.md) for programs and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
