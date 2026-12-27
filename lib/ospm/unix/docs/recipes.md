# neotales.ospm.unix recipes

Namespace `neotales.ospm.unix`. Backends: `Brew`, `MacPorts`, `FreeBsdPkg`, `FreeBsdPorts`, `Pkgin`. Every backend exposes `install` / `install_command`, `remove` / `remove_command`, `list` / `list_command`, `search` / `search_command`, `update` / `update_command`, `parse_list_output`, `parse_search_output`, `program`, and `is_available`. Running forms need `std.sys.Process`; `is_available` needs `std.sys.Env` and `std.sys.Fs`.

## Install a Homebrew package

```blood
pub fn install_ripgrep_brew() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ripgrep", .None)?
    neotales.ospm.unix.Brew.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Install a FreeBSD port with elevation

```blood
pub fn install_port() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("sysutils/ripgrep")?
    let pkg = neotales.ospm.core.PackageRef.new(name)
    neotales.ospm.unix.FreeBsdPorts.install(pkg, neotales.ospm.core.InstallOptions { allow_elevated: true })?
}
```

## Install a FreeBSD binary package (no version pinning)

```blood
pub fn install_pkg() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ripgrep", .None)?
    neotales.ospm.unix.FreeBsdPkg.install(pkg, neotales.ospm.core.InstallOptions { allow_elevated: true })?
}
```

The binary `pkg` backend cannot pin versions in this package: a versioned `PackageRef` is rejected rather than silently installing the latest release.

## Remove a package

```blood
pub fn remove_ripgrep() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("ripgrep")?
    neotales.ospm.unix.Brew.remove(name, neotales.ospm.core.RemoveOptions.new())?
}
```

## List and search

```blood
pub fn list_brew() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.Brew.list()?
}

pub fn search_brew() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.Brew.search("ripgrep")?
}
```

## Build a command without running it

```blood
let cmd = neotales.ospm.unix.MacPorts.install_command(
    neotales.ospm.core.PackageRef.from_strs("ripgrep", .None)?,
    neotales.ospm.core.InstallOptions.new())
assert cmd.program() == "port"
```

## Update per backend

```blood
pub fn refresh_brew() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.Brew.update(neotales.ospm.core.InstallOptions.new())?
}

pub fn selfupdate_ports() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.MacPorts.selfupdate()?
}
```

`MacPorts.selfupdate_command()` builds the same command without running it. `Pkgin.update` runs `pkgin update` (a catalogue refresh, never a bulk upgrade).

## Upgrade everything with pkgin

```blood
pub fn upgrade_all_pkgin() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.Pkgin.upgrade_all(neotales.ospm.core.InstallOptions { allow_elevated: true })?
}
```

`Pkgin` also exposes `full_upgrade` (and `full_upgrade_command`). Both need `std.sys.Process` in their running forms and fail with `OspmError`.

## Probe availability

```blood
pub fn brew_ready() -> bool needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.unix.Brew.is_available()
}

assert neotales.ospm.unix.Brew.program() == "brew"
assert neotales.ospm.unix.FreeBsdPkg.program() == "pkg"
assert neotales.ospm.unix.FreeBsdPorts.program() == "make"
assert neotales.ospm.unix.Pkgin.program() == "pkgin"
```
