# neotales.ospm.unix reference

Namespace `neotales.ospm.unix`, package version 0.0.3. Depends on `neotales.ospm.core` and `neotales.exec`. Constant `DEFAULT_TIMEOUT_MS` = 300000.

## Backends and programs

| Backend | Host family | `program()` |
| --- | --- | --- |
| `Brew` | macOS | `brew` |
| `MacPorts` | macOS | `port` |
| `FreeBsdPkg` | FreeBSD | `pkg` |
| `FreeBsdPorts` | FreeBSD | `make` |
| `Pkgin` | NetBSD | `pkgin` |

## Common operations (every backend)

| Operation | Running form | Command form |
| --- | --- | --- |
| Install | `install(pkg: PackageRef, opts: InstallOptions)` | `install_command(pkg, opts)` |
| Remove | `remove(name: PackageName, opts: RemoveOptions)` | `remove_command(name, opts)` |
| List | `list() -> Vec<InstalledPackage>` | `list_command() -> Command` |
| Search | `search(query: str) -> Vec<SearchEntry>` | `search_command(query)` |
| Update | `update(opts: InstallOptions)` | `update_command(opts)` |
| Parse | `parse_list_output(text)`, `parse_search_output(text)` | (none) |
| Probe | `is_available() -> bool`, `program() -> str` | (none) |

Running forms need `std.sys.Process` and fail with `OspmError`. `is_available` needs `std.sys.Env` and `std.sys.Fs`. Elevation follows `InstallOptions.allow_elevated`.

## Backend specifics

- `MacPorts`: extra `selfupdate()` / `selfupdate_command()` for the ports self-update step, separate from the shared `update` operation.
- `Pkgin`: extra `upgrade_all(opts)` / `upgrade_all_command(opts)` and `full_upgrade(opts)` / `full_upgrade_command(opts)`. Its shared `update` runs `pkgin update` only (the facade reports `RefreshSources`, never `FullUpgrade`, for `Pkgin`).
- `FreeBsdPkg` and `FreeBsdPorts`: versioned install requests are rejected where the tool cannot pin a version, instead of installing the latest release silently.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Install, remove, list, search, and update for `Brew`, `MacPorts`, `FreeBsdPkg`, `FreeBsdPorts`, `Pkgin` | Linux managers (`apt`, `pacman`, and others): see `neotales.ospm.linux` |
| `MacPorts.selfupdate` and `Pkgin.upgrade_all` / `full_upgrade` | OpenBSD ports/package tools: no backend exists in this package |
| Version-pinned installs where the backend supports them | Version pins on backends that cannot pin: rejected, not silently dropped |
| Pure parsing of captured list/search output per backend | Parsing output of tools not owned by a listed backend |
