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
  which case the program becomes `sudo -- <manager>`, or `sudo -n -- <manager>`
  when the operation is also non-interactive (the default), so a missing
  credential cache fails immediately instead of prompting invisibly on a piped
  terminal. There is no implicit sudo. When elevation is refused and the
  manager needs root, the manager's own failure is reported as a sanitized
  `CommandFailed` naming the manager (not `sudo`).
- **Non-interactive by default.** `non_interactive: true` (the core default)
  adds each manager's no-prompt flags (`apt -y`, `pacman --noconfirm`,
  `dnf -y`, `yum -y`, `zypper --non-interactive`, `flatpak --noninteractive`;
  `apk` has no confirmation flag to add).
- **Operand validation.** The execution helpers (`install`/`remove`) reject
  operands a Linux manager would misread, before anything runs: local
  package-file paths and suffixes (`foo.rpm`, `dir/evil.rpm`, `foo.apk`,
  `pkg.deb`, `app.flatpak`), path-like or `@scope/pkg` names, a trailing `-`
  (which `apt-get install` reads as "remove"), and versions carrying `/` or
  glob/comparison syntax (`1.0/sid`, `*`, `>1.0`). `Flatpak` additionally
  requires a reverse-DNS application ID (`org.mozilla.firefox`; see
  `Flatpak.is_valid_app_id`). Name failures are `OspmError.InvalidPackageName`,
  version failures `OspmError.InvalidVersion`. The pure `*_command` builders
  cannot fail without changing the `neotales.ospm` facade signatures this
  package must stay compatible with, so they do not re-validate beyond the
  core types — prefer the execution helpers, or check operands the same way
  before running a builder's command yourself (in particular,
  `Manager.install_command` can still build an unvalidated operand).
- **Sanitized errors.** Non-zero exits become
  `OspmError.command_failed(program, code, stderr)`, which sanitizes the
  detail (ANSI/control stripping, URL-credential redaction, capping) before
  it can reach a log. Spawn failures map by kind (`NotFound` →
  `NotAvailable`, `SpawnFailed`/`InvalidCommand`/`IoError` → `IoError`).
  Timeouts map to `CommandFailed(program, -1, "timed out")`. Captured output
  is decoded lossily, so invalid UTF-8 never surfaces as an error here (the
  exhaustive `ParseError` mapping arm is unreachable from `output()`).
- **Timeouts.** Every command carries a timeout: a non-zero
  `opts.timeout_ms` is used as given, and `0` means the backend default of
  300 seconds (the core contract), applied to mutating commands and to
  `list`/`search` queries alike. A stalled mirror, package-manager lock,
  debconf prompt, or credential prompt can therefore never hang the caller
  forever.
- **Environment.** Query commands (`list`/`search`) and non-interactive
  `apt-get` commands set `LC_ALL=C` so banner/header parsing is
  locale-independent; non-interactive `apt-get` also sets
  `DEBIAN_FRONTEND=noninteractive` (the `-y` flag alone does not suppress
  debconf/dpkg prompts). Query commands also get an empty stdin and a
  standard `PATH`. Caveat: `neotales.exec` environment is an exact
  replacement list, and the execution helpers cannot overlay the inherited
  environment (`std.sys.Env.vars()` exists, but wiring it in would add an
  `std.sys.Env` need the `neotales.ospm` facade does not hold), so those
  commands do not inherit `HOME`, proxy variables, or other inherited
  settings; `sudo` may additionally strip the variables unless sudoers keeps
  them. Interactive commands keep the inherited environment unchanged.

## Examples

```blood
pub fn install_curl_elevated() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0-1"))?
    let opts = neotales.ospm.core.InstallOptions { allow_elevated: true }
    neotales.ospm.linux.Apt.install(pkg, opts)?
}
// runs: sudo -n -- apt-get install -y -- curl=8.5.0-1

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
metacharacter/C1/bidi queries), `update_command(opts)`, the execution
helpers `install` / `remove` / `list` / `search` / `update`, and the pure
parsers `parse_list_output(text)` / `parse_search_output(text)`. Elevated
commands shown below as `sudo [-- -n]`-prefixed follow the safety model
above; timeouts and query/`apt` environments are described there rather
than per row.

| Backend | Program(s) | Install | Remove | List | Search | Update (sources) | Version pin |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Apt` | `apt-get`, `dpkg-query`, `apt-cache` | `apt-get install [-y] [--reinstall] -- name=ver` | `apt-get remove [-y] [--purge] -- name` | `dpkg-query -l` | `apt-cache search -- q` | `apt-get update` | `name=ver` |
| `Pacman` | `pacman` | `pacman -S [--noconfirm] [--overwrite *] -- name` | `pacman -R[ns] [--noconfirm] -- name` | `pacman -Q` | `pacman -Ss -- q` | `pacman -Syu` (full upgrade) | not encoded (no `-S` pin syntax) |
| `Dnf` | `dnf` | `dnf install [-y] name-ver` | `dnf remove [-y] name` | `dnf list --installed` | `dnf search q` | `dnf makecache` | `name-ver` |
| `Yum` | `yum` | `yum install [-y] name-ver` | `yum remove [-y] name` | `yum list installed` | `yum search q` | `yum makecache` | `name-ver` |
| `Apk` | `apk` | `apk add [--force] -- name=ver` | `apk del -- name` | `apk info -v` | `apk search -v -- q` | `apk update` | `name=ver` |
| `Zypper` | `zypper` | `zypper [--non-interactive] install -- name=ver` | `zypper [--non-interactive] remove -- name` | `zypper packages --installed-only` | `zypper search -- q` | `zypper [--non-interactive] refresh` | `name=ver` |
| `Flatpak` | `flatpak` | `flatpak install <--user\|--system> [--noninteractive] -- name` | `flatpak uninstall --user [--noninteractive] -- name` | `flatpak list --app --columns=application,version` | `flatpak search --columns=application,version -- q` | `flatpak update <scope> --appstream` | not encoded |

Notes per backend:

- **dnf/yum** emit no `--` separator: DNF5 rejects `--` after a subcommand,
  and the operand is a validated `PackageName` plus (in `install`) a
  validated version with no `/`/glob characters, so it can never be read as
  a flag or a local `.rpm` path. Argument order and flags mirror the Rust
  `rpm_cli` helpers. `dnf`/`yum` `search` treats a "no matches" non-zero
  exit as an empty result.
- **pacman** version pins are not encoded because `pacman -S` has no
  `name=version` syntax; the bare validated name is used (a present version
  is still validated). `opts.force` emits `--overwrite '*'` (pacman removed
  `-f`/`--force` in 5.1). `Pacman.update` is a full system upgrade
  (`pacman -Syu`), unlike the other backends' index-only refresh — driving
  `Manager.update` therefore means different things per manager; call
  `pacman -Sy` yourself through a hand-built command if you only want an
  index refresh on Arch.
- **flatpak** scope comes from `InstallOptions.global` on install/update
  (`--system` vs `--user`). `RemoveOptions` has no scope field, so
  `remove_command` always targets `--user`; remove a system app with a
  hand-built `neotales.exec.Command`. Install/remove operands must be
  reverse-DNS app IDs (see the safety model above).
- **apt list** keeps only `dpkg-query -l` rows whose status is a real dpkg
  status reporting the package installed (second status character `i`:
  `ii`, `hi`, ...), so removed-but-config-remains (`rc`) rows and diagnostic
  lines are excluded. `apt` search reports no version (empty `version`).
- **apk** list/search fold the `-rN` revision segment into the version
  (`curl-8.5.0-r1` → name `curl`, version `8.5.0-r1`).
- **zypper** parsing is header-driven: column positions are read from the
  printed `S | Name | Type | Version | Arch | Repository` header (any
  permutation, `S` or spelled-out `Status`), installed rows are those whose
  status column starts with `i`, and search exit code `104` (capability not
  found) returns an empty list. The default `zypper search` table has no
  version column, so search versions are empty and the summary becomes the
  description; the detailed (`-s`) table's `Version` column becomes the
  version while the summary still becomes the description, and its
  `Repository` column has no `SearchEntry` field to land in and is ignored.
- **dnf/yum search** parses `name : description` lines; search versions are
  empty (the search table reports none).

## Parsers

`parse_list_output` / `parse_search_output` are pure text → record functions
(`Vec<InstalledPackage>` / `Vec<SearchEntry>` from core). They report every
row the manager printed — query filtering stays the caller's job, mirroring
the Rust backends' unfiltered upstream results. Header, separator, banner,
and diagnostic lines are skipped per backend as documented above; search
descriptions are split at the first delimiter only, so a description
containing ` - ` or ` : ` is kept whole.

## Develop

```sh
blood test lib/ospm/linux
blood check lib/ospm/linux
blood lint lib/ospm/linux
```

Tests cover every backend's exact argv (program + arguments, elevation with
and without `-n`, non-interactive on/off, version pins, `pacman --overwrite`,
`yum list installed`), the 300 s default-timeout rule, the `LC_ALL=C` /
`DEBIAN_FRONTEND=noninteractive` environments, search-query validation
(including length boundaries, C1 controls, and bidi/format characters),
backend operand validation (path/file-suffix/glob confusion, Flatpak app
IDs, apt trailing `-`), parser fixtures for each output shape (banners,
diagnostics, delimiter-bearing descriptions, `Status` headers, detailed
zypper tables), `ExecError`→`OspmError` mapping with stderr credential
redaction, `is_available` against `MemFs` + `Env.Test`, a missing-program
mapping check on the host, the execution helpers for all seven backends
under `std.sys.Process.Test`, and a live Alpine `apk info -v` leg that runs
when a Docker daemon is available.
