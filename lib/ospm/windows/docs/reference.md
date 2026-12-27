# neotales.ospm.windows reference

Namespace `neotales.ospm.windows`, package version 0.0.3. Depends on `neotales.ospm.core` and `neotales.exec`. Constants: `DEFAULT_CLI_TIMEOUT_MS` = 300000, `DEFAULT_INSTALLER_TIMEOUT_MS` = 900000.

## Backends and programs

| Backend | `program()` |
| --- | --- |
| `Winget` | `winget` |
| `Chocolatey` | `choco` |
| `Scoop` | `scoop.cmd` on Windows targets, `scoop` elsewhere |

## Common operations (every backend)

| Operation | Running form | Command form |
| --- | --- | --- |
| Install | `install(pkg: PackageRef, opts: InstallOptions)` | `install_command(pkg, opts)`, `checked_install_command(pkg, opts)` |
| Remove | `remove(name: PackageName, opts: RemoveOptions)` | `remove_command(name, opts)`, `checked_remove_command(name, opts)` |
| List | `list() -> Vec<InstalledPackage>` | `list_command() -> Command` |
| Search | `search(query: str) -> Vec<SearchEntry>` | `search_command(query)` |
| Upgrade one | `upgrade(pkg, opts)` | `upgrade_command(pkg, opts)`, `checked_upgrade_command(pkg, opts)` |
| Update all | `update(opts: InstallOptions)` | `update_command(opts)` |
| Parse | `parse_list_output(text)`, `parse_search_output(text)` | (none) |
| Probe | `is_available() -> bool`, `program() -> str` | (none) |

The `checked_*_command` forms validate first and fail with `OspmError`; the plain `*_command` forms build argv without that check. Running forms need `std.sys.Process`; `is_available` needs `std.sys.Env` and `std.sys.Fs`.

Facade note: `Chocolatey.update` (`choco upgrade all`) and `Scoop.update` (`scoop update`) are bulk upgrades (`UpdateBehavior.FullUpgrade`); `Winget.update` refreshes sources (`winget source update`).

## WinInstaller

| Variant | File names | Silent install driver |
| --- | --- | --- |
| `Msi` | `.msi` | `msiexec` |
| `Msix` | `.msix`, `.appx` | PowerShell `Add-AppxPackage` |
| `Nsis` | `.exe` | NSIS silent switch `/S` |
| `InnoSetup` | `.exe` | Inno Setup switches `/VERYSILENT /NORESTART` |

Helpers: `from_extension(path) -> Option<WinInstaller>`, `is_valid_path(path) -> bool`, `installer_command(kind, path)` (needs `std.sys.Env`), `installer_command_with_root(kind, path, root)`, and `install(kind, path)` (needs `std.sys.Process` and `std.sys.Env`).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Install, remove, list, search, single-package upgrade, and update-all for `Winget`, `Chocolatey`, `Scoop` | Other Windows package tools (for example user-level or enterprise deployment tooling): no backend exists in this package |
| Checked command builders that validate before constructing argv | Running a builder result is the caller's choice: `*_command` forms execute nothing |
| Local silent installs for MSI, MSIX/AppX, NSIS, and Inno Setup files | Portable ZIP installs and driver packages: no plan builder exists for them |
| Pure parsing of captured list/search output per backend | Parsing output of tools other than the owning backend |
