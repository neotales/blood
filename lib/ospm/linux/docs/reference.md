# neotales.ospm.linux reference

Namespace `neotales.ospm.linux`, package version 0.0.3. Depends on `neotales.ospm.core` and `neotales.exec`.

## Backends and programs

| Backend | `program()` | `list_command` program | `search_command` program |
| --- | --- | --- | --- |
| `Apt` | `apt-get` | `dpkg-query` | `apt-cache` |
| `Pacman` | `pacman` | `pacman` | `pacman` |
| `Dnf` | `dnf` | `dnf` | `dnf` |
| `Yum` | `yum` | `yum` | `yum` |
| `Apk` | `apk` | `apk` | `apk` |
| `Zypper` | `zypper` | `zypper` | `zypper` |
| `Flatpak` | `flatpak` | `flatpak` | `flatpak` |

## Common operations (every backend)

| Operation | Running form | Command form |
| --- | --- | --- |
| Install | `install(pkg: PackageRef, opts: InstallOptions)` | `install_command(pkg, opts)` |
| Remove | `remove(name: PackageName, opts: RemoveOptions)` | `remove_command(name, opts)` |
| List | `list() -> Vec<InstalledPackage>` | `list_command() -> Command` |
| Search | `search(query: str) -> Vec<SearchEntry>` | `search_command(query)` |
| Refresh/update | `update(opts: InstallOptions)` | `update_command(opts)` |
| Parse | `parse_list_output(text)`, `parse_search_output(text)` | (none) |
| Probe | `is_available() -> bool`, `program() -> str` | (none) |

Running forms need `std.sys.Process` and fail with `OspmError`. `is_available` needs `std.sys.Env` and `std.sys.Fs` and probes the program with `neotales.exec.which`. Command builders return `neotales.exec.Command` argv vectors (prefixed with `sudo -n --` when `allow_elevated` is set) and fail only in `search_command`, where the query is validated.

## Backend specifics

- `Apt`: install builds `apt-get install -y -- name=version` when a version is pinned; list uses `dpkg-query`; search uses `apt-cache`; update runs `apt-get update`.
- `Pacman`: list runs `pacman -Q` (`name version` lines); update runs the full `pacman -Syu` upgrade. The facade reports `UpdateBehavior.FullUpgrade` for this backend.
- `Dnf`: list builds `dnf list --installed`; update runs `dnf makecache`.
- `Yum`: legacy RPM counterpart of `Dnf`, built on the `yum` program.
- `Apk`: install builds `apk add`; remove builds `apk del -- name`; list/search use `apk info -v` / `apk search -v`.
- `Zypper`: openSUSE backend on the `zypper` program.
- `Flatpak`: additionally exports `is_valid_app_id(id: str) -> bool`. Install and update take a scope derived from `InstallOptions.global`; list builds `flatpak list --app --columns=application,version`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Install, remove, list, search, and update for all seven backends | `snap` and other Linux package tools: no backend exists in this package |
| Elevation via `InstallOptions.allow_elevated` (`sudo -n --` prefix) | Interactive prompting: `non_interactive` defaults to true and commands are built non-interactively |
| Pure parsing of captured list/search output per backend | Parsing output of tools other than the owning backend |
| Flatpak app-id validation (`Flatpak.is_valid_app_id`) | Remote management (adding/removing repositories or remotes): no such operations are exported |
