# neotales.ospm.linux recipes

Namespace `neotales.ospm.linux`. Backends: `Apt`, `Pacman`, `Dnf`, `Yum`, `Apk`, `Zypper`, `Flatpak`. Every backend exposes the same shape: `install` / `install_command`, `remove` / `remove_command`, `list` / `list_command`, `search` / `search_command`, `update` / `update_command`, `parse_list_output`, `parse_search_output`, `program`, and `is_available`. Running forms need `std.sys.Process`; `is_available` needs `std.sys.Env` and `std.sys.Fs`; all fail with `neotales.ospm.core.OspmError` where the signature says so.

## Install a pinned package with apt, elevated

```blood
pub fn install_curl() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0-1"))?
    let opts = neotales.ospm.core.InstallOptions { allow_elevated: true }
    neotales.ospm.linux.Apt.install(pkg, opts)?
}
```

## Install with pacman, unprivileged options left at defaults

```blood
pub fn install_ripgrep() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ripgrep", .None)?
    neotales.ospm.linux.Pacman.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Build a command without running it

```blood
let cmd = neotales.ospm.linux.Dnf.install_command(
    neotales.ospm.core.PackageRef.from_strs("ripgrep", .None)?,
    neotales.ospm.core.InstallOptions.new())
assert cmd.program() == "dnf"
```

With `allow_elevated: true` the same call builds a `sudo -n -- dnf ...` command instead.

## List installed packages per backend

```blood
pub fn list_apt() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Apt.list()?
}

pub fn list_dnf() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Dnf.list()?
}
```

For apt, `list_command()` builds a `dpkg-query` command; for dnf it builds `dnf list --installed`.

## Search per backend

```blood
pub fn search_apt() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Apt.search("ripgrep")?
}

pub fn search_pacman() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Pacman.search("ripgrep")?
}
```

`Apt.search_command(query)` builds an `apt-cache` command. The other backends search through their own program.

## Remove a package

```blood
pub fn remove_curl() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("curl")?
    neotales.ospm.linux.Apt.remove(name, neotales.ospm.core.RemoveOptions { purge: true })?
}
```

`RemoveOptions.purge` asks the backend to also remove configuration files where the tool supports it.

## Refresh indexes, or upgrade with pacman

```blood
pub fn refresh_apt() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Apt.update(neotales.ospm.core.InstallOptions.new())?
}

pub fn upgrade_arch() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Pacman.update(neotales.ospm.core.InstallOptions { allow_elevated: true })?
}
```

`Apt.update` runs `apt-get update`; `Pacman.update` runs the full `pacman -Syu` upgrade; `Dnf.update` runs `dnf makecache`.

## Probe availability and read the program name

```blood
pub fn apt_ready() -> bool needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.linux.Apt.is_available()
}

assert neotales.ospm.linux.Apt.program() == "apt-get"
assert neotales.ospm.linux.Pacman.program() == "pacman"
assert neotales.ospm.linux.Flatpak.program() == "flatpak"
```

## Parse captured output yourself

```blood
let installed = neotales.ospm.linux.Pacman.parse_list_output("ripgrep 14.0.0-1\n")
assert installed.len() == 1u64
```

Parsing is per backend: each `parse_*_output` function matches its own tool's list and search formats.

## Flatpak app ids

```blood
assert neotales.ospm.linux.Flatpak.is_valid_app_id("org.example.App")
assert !neotales.ospm.linux.Flatpak.is_valid_app_id("-rf")
```

Flatpak install scope follows `InstallOptions.global` (system vs user scope is decided by the backend from the options).
