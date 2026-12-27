# neotales.ospm reference

Namespace `neotales.ospm`, package version 0.0.3. Depends on `neotales.ospm.core`, `neotales.ospm.linux`, `neotales.ospm.unix`, `neotales.ospm.windows`, `neotales.ospm.lang_tools`, and `neotales.exec`.

## Manager: all 32 values

System managers (15), each delegated to its backend package:

| Manager | Backend package | Program (`Manager.program`) |
| --- | --- | --- |
| `Apt` | `neotales.ospm.linux` | `apt-get` |
| `Pacman` | `neotales.ospm.linux` | `pacman` |
| `Dnf` | `neotales.ospm.linux` | `dnf` |
| `Yum` | `neotales.ospm.linux` | `yum` |
| `Apk` | `neotales.ospm.linux` | `apk` |
| `Zypper` | `neotales.ospm.linux` | `zypper` |
| `Flatpak` | `neotales.ospm.linux` | `flatpak` |
| `Brew` | `neotales.ospm.unix` | `brew` |
| `MacPorts` | `neotales.ospm.unix` | `port` |
| `FreeBsdPkg` | `neotales.ospm.unix` | `pkg` |
| `FreeBsdPorts` | `neotales.ospm.unix` | `make` |
| `Pkgin` | `neotales.ospm.unix` | `pkgin` |
| `Winget` | `neotales.ospm.windows` | `winget` |
| `Chocolatey` | `neotales.ospm.windows` | `choco` |
| `Scoop` | `neotales.ospm.windows` | `scoop.cmd` on Windows targets, `scoop` elsewhere |

Language tools (17), delegated to `neotales.ospm.lang_tools`: `Cargo`, `Uv`, `Pipx`, `Npm`, `Pnpm`, `Bun`, `Deno`, `Go`, `Dotnet`, `Gem`, `Composer`, `Cabal`, `Luarocks`, `Jbang`, `Mint`, `Mix`, `Rv`.

`Manager.all()` returns all 32 in declaration order. `Manager.kind(m)` maps to `neotales.ospm.core.ManagerKind`; `Manager.from_kind` reverses it and returns `.None` for `ManagerKind.Archive`.

## Manager methods

| Method | Notes |
| --- | --- |
| `name(m)`, `program(m)` | Short name (`"apt"`) and executable name. |
| `is_available(m)` | Probes the program on the host; needs `Env`, `Fs`. |
| `is_system(m)`, `is_lang_tool(m)` | Partition of the 32 values into 15 + 17. |
| `to_lang_tool(m)` | `Option<LangTool>`; `.None` for system managers. |
| `supports_search(m)`, `supports_update(m)` | True exactly for the 15 system managers. |
| `supports_remove(m)`, `supports_list(m)` | Per-manager capability flags. |
| `update_behavior(m)` | `RefreshSources`, `FullUpgrade`, or `Unsupported`; see below. |

## Operations

Each operation has a running form (needs `std.sys.Process`, fails with `OspmError`) and a `*_command` form returning `neotales.exec.Command`:

- `install(m, pkg: PackageRef, opts: InstallOptions)` and `install_command`
- `remove(m, name: PackageName, opts: RemoveOptions)` and `remove_command`
- `list(m) -> Vec<InstalledPackage>` and `list_command`
- `search(m, query: str) -> Vec<SearchEntry>` and `search_command` (system managers only)
- `update(m, opts: InstallOptions)` and `update_command` (system managers only)

Language-tool `search` and `update` arms fail with `OspmError.NotAvailable`. Argument shapes, elevation rules (from `InstallOptions.allow_elevated`), timeouts, and sanitized error mapping stay exactly the backend's.

## UpdateBehavior

| Value | Meaning | Managers |
| --- | --- | --- |
| `RefreshSources` | Index/catalogue refresh only (for example `apt-get update`, `dnf makecache`, `pkgin update`, `winget source update`) | All system managers except the three below |
| `FullUpgrade` | Bulk upgrade of every installed package | `Pacman` (`pacman -Syu`), `Chocolatey` (`choco upgrade all`), `Scoop` (`scoop update`) |
| `Unsupported` | No update command exists | All 17 language tools |

## HostOs and detection

`HostOs`: `Linux`, `MacOs`, `Windows`, `FreeBsd`, `NetBsd`, `Other`. `HostOs.current()` reads `std.os.target()`.

| Function | Returns |
| --- | --- |
| `detect_system_managers()` / `detect_system_managers_on(os)` | Available system managers for the host family, in priority order |
| `detect_primary_system_manager()` / `detect_primary_system_manager_on(os)` | First available system manager, or `.None` |
| `detect_lang_tools()` | Available language tools, in `LangTool.all()` order |
| `detect_all()` / `detect_all_on(os)` | System managers for the family, then language tools |

All detection functions need `std.sys.Env` and `std.sys.Fs`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| All 32 managers above, for install, remove, and list | `ManagerKind.Archive`: no facade manager, `from_kind` returns `.None` |
| Search and update for the 15 system managers | Search and update for language tools: `OspmError.NotAvailable` |
| `FullUpgrade` semantics named explicitly for `Pacman`, `Chocolatey`, `Scoop` | Treating `update` as a refresh on those three: `update_behavior` reports `FullUpgrade` |
| Host-family detection with `_on(os)` test variants | Detection on `HostOs.Other`: no system candidates |
