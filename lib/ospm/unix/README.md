# neotales.ospm.unix (Blood)

Unix package-manager CLI backends — Homebrew (`brew`), MacPorts (`port`),
FreeBSD binary `pkg`, FreeBSD Ports (`make` in the ports tree), and NetBSD
`pkgin` — built on the validated types in `neotales.ospm.core` and structured
process execution in `neotales.exec`. A Blood port of the CLI backends in
[`rs-ospm`'s unix crate](https://github.com/neotales/rs-ospm/tree/dev/unix).
No shell is ever involved: every operation is a `neotales.exec.Command` argv
vector built from a validated `PackageName`/`PackageRef`, and every failure
surfaces as a sanitized `neotales.ospm.core.OspmError`.

## Install

This package lives at `lib/ospm/unix` in the `neotales/blood` workspace and
depends on `neotales.ospm.core` and `neotales.exec`:

```blood
Package {
    name: "neotales.ospm.unix"
    deps: [
        Dep { name: "neotales.ospm.core" }
        Dep { name: "neotales.exec" }
    ]
}
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.unix.` / `neotales.ospm.core.` prefixes.

## Safety model (shared by every backend)

- **Structured argv only.** Builders return `neotales.exec.Command` values;
  operands are validated core types, never interpolated strings.
- **Elevation is explicit opt-in** (`sudo -- <program>`) when
  `allow_elevated` is set — with one exception: **Brew never elevates**
  (Homebrew refuses to run as root, so `allow_elevated` is ignored there).
- **Non-interactive by default**, using each tool's own flag: `brew --no-ask`,
  `pkg -y`, `pkgin -y` (before the verb), ports `BATCH=yes`. MacPorts has no
  confirmation flag to add.
- **Sanitized errors.** Non-zero exits become
  `OspmError.command_failed(program, code, sanitize_stderr_default(stderr))`.
  Spawn failures map by kind (`NotFound` → `NotAvailable`, others → `IoError`).
- **Timeouts** from a non-zero `opts.timeout_ms` are applied to the command.

## Examples

```blood
pub fn install_ripgrep_from_ports() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.new(
        neotales.ospm.core.PackageName.new("sysutils/ripgrep")?)
    let opts = neotales.ospm.core.InstallOptions { allow_elevated: true }
    neotales.ospm.unix.FreeBsdPorts.install(pkg, opts)?
}
// runs: sudo -- make -C /usr/ports/sysutils/ripgrep BATCH=yes install clean

pub fn freebsd_search(q: str) -> Vec<neotales.ospm.core.SearchEntry> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.unix.FreeBsdPkg.search(q)?
}
// runs: pkg search -i -q -S name -- <q>; exit 1 with empty output = no match
```

## Backends and exact commands

Every backend exposes the same shape: `program()`, `is_available()`,
`install_command(pkg, opts)`, `remove_command(name, opts)`,
`list_command()`, `search_command(query)` (fails `InvalidPackageName` for
unusable queries), `update_command(opts)`, the execution helpers
`install` / `remove` / `list` / `search` / `update`, and the pure parsers
`parse_list_output(text)` / `parse_search_output(text)`.

| Backend | Program(s) | Install | Remove | List | Search | Update (sources) | Version pin |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Brew` | `brew` | `brew install [--no-ask] -- name@ver` | `brew uninstall -- name` | `brew list --versions` | `brew search -- q` | `brew update` | `name@ver` |
| `MacPorts` | `port` | `port install -- name@ver` | `port uninstall -- name` | `port installed` | `port search --line -- q` | `port sync` | `name@ver` |
| `FreeBsdPkg` | `pkg` | `pkg install [-y] -- name` | `pkg delete [-y] -- name` | `pkg query '%n\t%v'` | `pkg search -i -q -S name -- q` | `pkg update` | not encoded |
| `FreeBsdPorts` | `make` (`pkg` for queries) | `make -C /usr/ports/<origin> [BATCH=yes] install clean` | `make -C /usr/ports/<origin> deinstall` | `pkg info -ao` | `make -C /usr/ports -- quicksearch key=<q>` | `pkg update` (see note) | not encoded |
| `Pkgin` | `pkgin` | `pkgin [-y] install name` | `pkgin [-y] remove name` | `pkgin list` | `pkgin search q` | `pkgin [-y] upgrade` (**bulk**, see note) | not encoded |

Notes per backend:

- **Brew** installs formulae; casks (`brew install --cask`) have no
  `InstallOptions` mapping and are deliberately not guessed. `brew list
  --versions` reports the first listed version per package; plain
  `brew search` prints bare tokens (no versions/descriptions), so search
  entries carry empty version/description and multi-word diagnostic lines
  are skipped.
- **MacPorts**: `update_command` is `port sync` (tree refresh only). The
  heavier `port selfupdate` is the separate explicit operation
  `MacPorts.selfupdate_command()` / `MacPorts.selfupdate()`, mirroring the
  Rust backend. Pseudo-port names (`all`, `installed`, `leaves`, ...) must
  not be passed as install operands — upstream forbids operating on them.
- **FreeBSD `pkg` search** follows `pkg-search(8)` exactly
  (`-i -q -S name --`): results are upstream regex matches preserved
  verbatim, split at the last `-` (versions never contain `-`; names like
  `py311-pip` may). Exit `1` with empty stdout *and* stderr is the upstream
  no-match result and returns an empty list. Live verification on a FreeBSD
  host is deferred to a BSD runner (the Rust crate documents the same).
- **FreeBSD Ports** names are origins (`category/port`); the ports dir is
  the fixed `/usr/ports`. `update_command` is `pkg update`: a ports tree is
  refreshed externally (svn/git), and there is no tree-refresh make target,
  so the catalog refresh is the honest source-update operation. Quicksearch
  parsing reads `Port:`/`Info:` fields (`Path:` is ignored; a
  `SearchEntry` has no path field).
- **Pkgin upgrade is bulk-only.** Upstream `pkgin upgrade` ignores package
  operands and upgrades the whole system, so `Pkgin.update_command` is the
  full-system `pkgin [-y] upgrade` and there is deliberately no per-package
  update builder (mirroring the Rust crate, which does not implement a
  per-package `Update` for pkgin).

## Parsers

`parse_list_output` / `parse_search_output` are pure text → record functions
(core `InstalledPackage` / `SearchEntry`). They report every row the tool
printed. Highlights: MacPorts strips the leading `@` from versions and reads
both tab-separated `--line` rows and whitespace fallbacks; FreeBSD `pkg`
list accepts the `%n\t%v` tab format with a `name-version`/`name version`
fallback; pkgin search drops the `=`/`<`/`>` comparison marker before the
description.

## Develop

```sh
blood test lib/ospm/unix
blood check lib/ospm/unix
blood lint lib/ospm/unix
```

Tests cover every builder's exact argv (including Brew's never-elevate rule
and the FreeBSD `pkg search` argument order), parser fixtures, search-query
validation, `is_available` on `MemFs` + `Env.Test`, and execution helpers
under `std.sys.Process.Test`.
