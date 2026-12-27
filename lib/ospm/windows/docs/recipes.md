# neotales.ospm.windows recipes

Namespace `neotales.ospm.windows`. Backends: `Winget`, `Chocolatey`, `Scoop`, plus the `WinInstaller` enum. Running forms need `std.sys.Process` (installer runs also need `std.sys.Env`) and fail with `neotales.ospm.core.OspmError`. Command builders need no capabilities except where noted.

## Search with winget

```blood
pub fn search_app() -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.windows.Winget.search("Example.App")?
}
```

## Install with Chocolatey

```blood
pub fn install_tool() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ripgrep", .None)?
    neotales.ospm.windows.Chocolatey.install(pkg, neotales.ospm.core.InstallOptions { allow_elevated: true })?
}
```

## List installed packages with Scoop

```blood
pub fn scoop_packages() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.windows.Scoop.list()?
}
```

## Upgrade one package

```blood
pub fn upgrade_one() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("Example.App", .None)?
    neotales.ospm.windows.Scoop.upgrade(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Build a checked command

The `checked_*_command` variants validate the package reference (including Windows command-line safety) before building argv, and can fail with `OspmError`:

```blood
pub fn checked_install() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("Example.App", .Some("1.0"))?
    neotales.ospm.windows.Winget.checked_install_command(pkg, neotales.ospm.core.InstallOptions.new())?
}

pub fn checked_remove() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("Example.App")?
    neotales.ospm.windows.Chocolatey.checked_remove_command(name, neotales.ospm.core.RemoveOptions.new())?
}

pub fn checked_upgrade() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("Example.App", .None)?
    neotales.ospm.windows.Scoop.checked_upgrade_command(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Remove a package

```blood
pub fn remove_app() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("Example.App")?
    neotales.ospm.windows.Winget.remove(name, neotales.ospm.core.RemoveOptions.new())?
}
```

## Identify a local installer by extension

```blood
assert neotales.ospm.windows.WinInstaller.from_extension("setup.msi") == .Some(neotales.ospm.windows.WinInstaller.Msi)
assert neotales.ospm.windows.WinInstaller.from_extension("bundle.msix") == .Some(neotales.ospm.windows.WinInstaller.Msix)
assert neotales.ospm.windows.WinInstaller.is_valid_path("C:\\tools\\setup.exe")
```

## Build, then run, a silent installer command

```blood
pub fn build_installer() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    neotales.ospm.windows.WinInstaller.installer_command_with_root(
        .Msi, "C:\\tools\\setup.msi", "C:\\tools")?
}

pub fn run_installer() -> () needs { std.sys.Process, std.sys.Env } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.windows.WinInstaller.install(.Msi, "C:\\tools\\setup.msi")?
}
```

`installer_command(kind, path)` needs `std.sys.Env`; `installer_command_with_root(kind, path, root)` takes the root explicitly and needs no capabilities. NSIS installers run with the silent switch `/S`; Inno Setup installers run with `/VERYSILENT /NORESTART`; MSIX/AppX packages go through PowerShell `Add-AppxPackage`.

## Probe availability

```blood
pub fn winget_ready() -> bool needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.windows.Winget.is_available()
}

assert neotales.ospm.windows.Chocolatey.program() == "choco"
assert neotales.ospm.windows.Winget.program() == "winget"
```
