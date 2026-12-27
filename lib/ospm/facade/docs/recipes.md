# neotales.ospm recipes

Patterns using the facade `Manager` enum. Running operations need `std.sys.Process`; detection needs `std.sys.Env` and `std.sys.Fs`. Command builders (`*_command`) need no capabilities and fail only where the signature says so.

## Detect the primary system manager

```blood
pub fn primary_manager() -> Option<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_primary_system_manager()
}
```

## Detect for a fixed host family (useful in tests)

```blood
pub fn linux_managers() -> Vec<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_system_managers_on(.Linux)
}

pub fn primary_on_linux() -> Option<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_primary_system_manager_on(.Linux)
}
```

`HostOs` variants: `Linux`, `MacOs`, `Windows`, `FreeBsd`, `NetBsd`, `Other`. Linux candidates are probed in the order `Apt`, `Dnf`, `Yum`, `Pacman`, `Apk`, `Zypper`, `Flatpak`; macOS probes `Brew`, `MacPorts`; Windows probes `Winget`, `Chocolatey`, `Scoop`; FreeBSD probes `FreeBsdPkg`, `FreeBsdPorts`; NetBSD probes `Pkgin`; `Other` probes nothing.

## Detect everything installed

```blood
pub fn everything() -> Vec<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_all()
}

pub fn every_tool() -> Vec<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_lang_tools()
}
```

`detect_all` returns the available system managers for the current host in priority order, followed by the available language tools in `LangTool.all()` order.

## Install a pinned package

```blood
pub fn install_pinned() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
    neotales.ospm.Manager.Apt.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Build the command without running it

```blood
pub fn curl_command() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
    neotales.ospm.Manager.Apt.install_command(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## List installed packages

```blood
pub fn installed() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Apt.list()?
}
```

## Search (system managers only)

```blood
pub fn search_curl() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Apt.search("curl")?
}
```

## Refresh sources or upgrade everything, on purpose

```blood
pub fn refresh_apt() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Apt.update(neotales.ospm.core.InstallOptions.new())?
}
```

Check `update_behavior()` first: `Apt.update` refreshes the package index only, while `Pacman`, `Chocolatey`, and `Scoop` perform a full upgrade.

```blood
assert neotales.ospm.Manager.Apt.update_behavior() == .RefreshSources
assert neotales.ospm.Manager.Pacman.update_behavior() == .FullUpgrade
assert neotales.ospm.Manager.Cargo.update_behavior() == .Unsupported
```

## Remove a package

```blood
pub fn remove_curl() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("curl")?
    neotales.ospm.Manager.Apt.remove(name, neotales.ospm.core.RemoveOptions.new())?
}
```

## Convert between Manager and ManagerKind

```blood
assert neotales.ospm.Manager.Apt.name() == "apt"
assert neotales.ospm.Manager.kind(neotales.ospm.Manager.Apt) == neotales.ospm.core.ManagerKind.Apt
assert neotales.ospm.Manager.from_kind(neotales.ospm.core.ManagerKind.Archive) == .None
```

`Manager.from_kind` returns `.None` for `ManagerKind.Archive`, which has no facade manager. `to_lang_tool` returns the matching `neotales.ospm.lang_tools.LangTool` for language managers and `.None` for system managers.

## Guard capability-specific calls

```blood
pub fn maybe_search(manager: neotales.ospm.Manager, query: str) -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    if manager.supports_search() {
        manager.search(query)?
    } else {
        []
    }
}
```
