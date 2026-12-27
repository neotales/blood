# neotales.ospm.windows

Builds Windows package-manager commands and local installer plans for winget, Chocolatey, and Scoop.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/windows --name neotales.ospm.windows
```

Depends on `neotales.ospm.core` and `neotales.exec`. Three manager backends (`Winget`, `Chocolatey`, `Scoop`) share the OSPM operation shape, and `WinInstaller` plans silent installs of local `.msi`, `.msix`, `.exe` (NSIS), and Inno Setup files. CLI commands use `DEFAULT_CLI_TIMEOUT_MS` (300000); installer runs use `DEFAULT_INSTALLER_TIMEOUT_MS` (900000).

## What you can do

**Build a winget install command.** ✨ Commands use structured arguments rather than a shell, so package names and versions reach the tool as separate argv entries.

```blood
let command = neotales.ospm.windows.Winget.search_command("Example.App")?
assert command.program() == "winget"
```

**Upgrade one package, or everything.** Each backend has `upgrade` / `upgrade_command` for a single package; Chocolatey and Scoop `update` operations upgrade all installed packages, which the facade reports as `FullUpgrade`. 📦

```blood
pub fn upgrade_app() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("Example.App", .None)?
    neotales.ospm.windows.Winget.upgrade(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

**Plan a local installer run.** `WinInstaller.from_extension` picks the silent-install recipe from a file name; `installer_command` builds the argv.

```blood
let kind = neotales.ospm.windows.WinInstaller.from_extension("setup.msi")
assert kind == .Some(neotales.ospm.windows.WinInstaller.Msi)
```

Package-manager executables must be installed on the Windows host. See the [recipes](docs/recipes.md) for install, upgrade, checked-command, and installer patterns, and the [reference](docs/reference.md) for programs and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
