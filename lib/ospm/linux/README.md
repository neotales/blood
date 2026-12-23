# neotales.ospm.linux (Blood)

Linux package-manager CLI backends — `apt`, `pacman`, `dnf`, `yum`, `apk`,
`zypper`, and `flatpak` — built on the validated types in
`neotales.ospm.core` and structured process execution in `neotales.exec`.
A Blood port of the CLI backends in
[`rs-ospm`'s linux crate](https://github.com/neotales/rs-ospm/tree/dev/linux).
No shell is ever involved: every operation is a `neotales.exec.Command`
argv vector built from a validated `PackageName`/`PackageRef`, and every
failure surfaces as a sanitized `neotales.ospm.core.OspmError`.

## Install

This package lives at `lib/ospm/linux` in the `neotales/blood` workspace
and depends on `neotales.ospm.core` and `neotales.exec`:

```blood
Package {
    name: "neotales.ospm.linux"
    deps: [
        Dep { name: "neotales.ospm.core" }
        Dep { name: "neotales.exec" }
    ]
}
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.linux.` / `neotales.ospm.core.` prefixes.

## Safety model (shared by every backend)

- **Structured argv only.** Builders return `neotales.exec.Command` values;
  operands are validated core types, never interpolated strings. Names that
  could be re-read as flags (leading `-`) cannot be constructed at all.
- **Elevation is explicit opt-in.** Commands run the manager directly unless
  `InstallOptions.allow_elevated` / `RemoveOptions.allow_elevated` is set, in
  which case the program becomes `sudo -- <manager>`. There is no implicit
  sudo. When elevation is refused and the manager needs root, the manager's
  own failure is reported as a sanitized `CommandFailed`.
- **Non-interactive by default.** `non_interactive: true` (the core default)
  adds each manager's no-prompt flags (`apt -y`, `pacman --noconfirm`,
  `dnf -y`, `zypper --non-interactive`, `flatpak --noninteractive`; `apk`
  has no confirmation flag to add).
- **Sanitized errors.** Non-zero exits become
  `OspmError.command_failed(program, code, sanitize_stderr_default(stderr))`:
  ANSI/control stripping, URL-credential redaction, and capping happen before
  the error can reach a log. Spawn failures map by kind (`NotFound` →
  `NotAvailable`, timeouts/unexpected kinds → `IoError`, invalid UTF-8 →
  `ParseError`).
- **Timeouts.** A non-zero `opts.timeout_ms` is applied to the built command;
  `0` means no timeout (the `neotales.exec` default).
- **Environment caveat (apt).** `DEBIAN_FRONTEND=noninteractive` is
  deliberately *not* set: Blood's `neotales.exec` environment is an exact
  replacement list, so setting one variable would strip the child's whole
  environment. `-y` is the non-interactive lever.

## Examples

```blood
pub fn install_curl_elevated() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0-1"))?
    let opts = neotales.ospm.core.InstallOptions { allow_elevated: true }
    neotales.ospm.linux.Apt.install(pkg, opts)?
}
// runs: sudo -- apt-get install -y -- curl=8.5.0-1

pub fn arch_installed() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.linux.Pacman.list()?
}
// runs: pacman -Q and parses "name version" lines

// Pure builders are testable without running anything:
let cmd = neotales.ospm.linux.Dnf.install_command(
    neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?,
    neotales.ospm.core.InstallOptions.new(),
)
// cmd.program() == "dnf", cmd.get_args() == ["install", "-y", "curl-8.5.0"]
```

Availability checks resolve through the host `PATH` (`neotales.exec.which`):

```blood
pub fn have_flatpak() -> bool needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.linux.Flatpak.is_available()
}
```

## Backends and exact commands

Every backend exposes the same shape (example shown for `Apt`):
`program()`, `is_available()`, `install_command(pkg, opts)`,
`remove_command(name, opts)`, `list_command()`, `search_command(query)`
(fails `InvalidPackageName` for empty/flag-like/untrimmed/over-long/
metacharacter queries), `update_command(opts)`, the execution helpers
`install` / `remove` / `list` / `search` / `update`, and the pure parsers
`parse_list_output(text)` / `parse_search_output(text)`.

| Backend | Program(s) | Install | Remove | List | Search | Update (sources) | Version pin |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Apt` | `apt-get`, `dpkg-query`, `apt-cache` | `apt-get install [-y] [--reinstall] -- name=ver` | `apt-get remove [-y] [--purge] -- name` | `dpkg-query -l` | `apt-cache search -- q` | `apt-get update` | `name=ver` |
| `Pacman` | `pacman` | `pacman -S [--noconfirm] [-f] -- name` | `pacman -R[ns] [--noconfirm] -- name` | `pacman -Q` | `pacman -Ss -- q` | `pacman -Syu` (full upgrade) | not encoded (no `-S` pin syntax) |
| `Dnf` | `dnf` | `dnf install [-y] name-ver` | `dnf remove [-y] name` | `dnf list --installed` | `dnf search q` | `dnf makecache` | `name-ver` |
| `Yum` | `yum` | `yum install [-y] name-ver` | `yum remove [-y] name` | `yum list --installed` | `yum search q` | `yum makecache` | `name-ver` |
| `Apk` | `apk` | `apk add [--force] -- name=ver` | `apk del -- name` | `apk info -v` | `apk search -v -- q` | `apk update` | `name=ver` |
| `Zypper` | `zypper` | `zypper [--non-interactive] install -- name=ver` | `zypper [--non-interactive] remove -- name` | `zypper packages --installed-only` | `zypper search -- q` | `zypper [--non-interactive] refresh` | `name=ver` |
| `Flatpak` | `flatpak` | `flatpak install <-user\|--system> [--noninteractive] -- name` | `flatpak uninstall --user [--noninteractive] -- name` | `flatpak list --app --columns=application,version` | `flatpak search --columns=application,version -- q` | `flatpak update <scope> --appstream` | not encoded |

Notes per backend:

- **dnf/yum** emit no `--` separator: DNF5 rejects `--` after a subcommand,
  and the operand is a validated `PackageName`, so it can never be read as a
  flag. Argument order and flags mirror the Rust `rpm_cli` helpers.
- **pacman** version pins are not encoded because `pacman -S` has no
  `name=version` syntax; the bare validated name is used.
- **flatpak** scope comes from `InstallOptions.global` on install/update
  (`--system` vs `--user`). `RemoveOptions` has no scope field, so
  `remove_command` always targets `--user`; remove a system app with a
  hand-built `neotales.exec.Command`.
- **apt list** keeps only `dpkg-query -l` rows whose status reports the
  package installed (second status character `i`: `ii`, `hi`, ...), so
  removed-but-config-remains (`rc`) rows are excluded. `apt` search reports
  no version (empty `version`).
- **apk** list/search fold the `-rN` revision segment into the version
  (`curl-8.5.0-r1` → name `curl`, version `8.5.0-r1`).
- **zypper** parsing is header-driven: column positions are read from the
  printed `S | Name | Type | Version | Arch | Repository` header (any
  permutation), installed rows are those whose status column starts with
  `i`, and search exit code `104` (capability not found) returns an empty
  list. The default `zypper search` table has no version column, so search
  versions are empty and the summary becomes the description.
- **dnf/yum search** parses `name : description` lines; search versions are
  empty (the search table reports none).

## Parsers

`parse_list_output` / `parse_search_output` are pure text → record functions
(`Vec<InstalledPackage>` / `Vec<SearchEntry>` from core). They report every
row the manager printed — query filtering stays the caller's job, mirroring
the Rust backends' unfiltered upstream results. Header, separator, banner,
and diagnostic lines are skipped per backend as documented above.

## Develop

```sh
blood test lib/ospm/linux
blood check lib/ospm/linux
blood lint lib/ospm/linux
```

Tests cover every builder's exact argv (program + arguments, elevation on/off,
non-interactive on/off, version pins), parser fixtures for each output shape,
search-query validation, `is_available` against `MemFs` + `Env.Test`, and the
execution helpers under `std.sys.Process.Test` (deterministic empty success).
