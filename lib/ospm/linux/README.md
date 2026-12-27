# neotales.ospm.linux

Linux package manager CLI backends for apt, pacman, dnf, yum, apk, zypper, and flatpak, built as validated argv vectors with no shell involved.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/linux --name neotales.ospm.linux
```

This package depends on `neotales.ospm.core` and `neotales.exec`. Every failure surfaces as a sanitized `neotales.ospm.core.OspmError`.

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
pub fn arch_installed() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Pacman.list()?
}
```

**Build a command without running it.** 🧪 Pure builders return a `neotales.exec.Command` you can inspect in tests.

```blood
let cmd = neotales.ospm.linux.Dnf.install_command(
    neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?,
    neotales.ospm.core.InstallOptions.new(),
)
assert cmd.program() == "dnf"
assert cmd.get_args() == ["install", "-y", "curl-8.5.0"]
```

**Check whether flatpak exists.** ✅ `is_available()` reads only the environment and filesystem layers you provide.

```blood
pub fn have_flatpak() -> bool needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.linux.Flatpak.is_available()
}
```

## Licence

[MIT](../../../LICENSE.md)
