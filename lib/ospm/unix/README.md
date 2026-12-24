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
- **Environment hygiene on every built command.** Brew commands carry
  `HOMEBREW_NO_AUTO_UPDATE=1`, `HOMEBREW_NO_AUTOREMOVE=1`,
  `HOMEBREW_NO_INSTALL_CLEANUP=1`, `HOMEBREW_NO_INSTALLED_DEPENDENTS_CHECK=1`,
  and `NONINTERACTIVE=1` — plus `HOMEBREW_NO_INSTALL_UPGRADE=1` on installs —
  so a `brew install`/`uninstall`/`search` can never silently auto-update,
  autoremove dependents, clean cached kegs, or upgrade the target. Every
  other backend sets `LC_ALL=C` so tool diagnostics stay in the English
  forms the parsers match on. Caveat: `neotales.exec.Command` environment
  is an exact-replacement list, and the pure builders cannot snapshot the
  inherited environment (`std.sys.Env.vars()`) without taking an
  `std.sys.Env` service their facade-compatible signatures do not carry —
  so the safety variables are set as exact entries rather than merged
  over the inherited environment. Seeding execution from the parent
  environment is a follow-up for `neotales.exec`/the facade, deliberately
  not faked here.
- **Backend validation runs before execution.** The pure builders keep
  their facade-compatible infallible signatures; the execution helpers
  (`install`/`remove`) enforce each backend's name/version rules before
  building or running anything: Brew formula shape and `name@version`
  alphabet, MacPorts pseudo-port rejection (all 11 names,
  case-insensitively) and plain-name shape, FreeBSD `pkg`/`pkgin`
  bare-name shape, and FreeBSD Ports two-segment `<category>/<port>`
  origins. Package names with traversal segments, arch qualifiers
  (`name:amd64`), or scoped `@scope/pkg` shapes are refused by the
  backends that cannot interpret them.
- **Pinned versions are never silently dropped.** `FreeBsdPkg`,
  `FreeBsdPorts`, and `Pkgin` have no version-pin operand, so their
  `install` fails with `OspmError.InvalidVersion` when `pkg.version` is
  set instead of installing the latest package. Brew encodes the pin as
  `name@version`; MacPorts passes it as a separate `@version` argument.
- **Sanitized errors.** Non-zero exits become
  `OspmError.command_failed(program, code, stderr)` (the core constructor
  sanitizes program and detail). Spawn failures map by kind
  (`NotFound` → `NotAvailable`, others → `IoError`).
- **Timeouts are always bounded.** `opts.timeout_ms: 0` selects the
  backend default of 300 s (`DEFAULT_TIMEOUT_MS`) rather than running
  unbounded, a non-zero `timeout_ms` wins, and `list`/`search`/
  `selfupdate` — which take no options — always run under the default.
  Effect-only commands (`install`/`remove`/`update`) discard stdout
  instead of capturing-and-throwing-away up to the capture cap, so a
  long ports build cannot abort mid-install on captured output.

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
| `Brew` | `brew` | `brew install --formula [--no-ask] -- name@ver` | `brew uninstall --formula -- name` | `brew list --formula --versions` | `brew search -- q` | `brew update` | `name@ver` |
| `MacPorts` | `port` | `port install -- name [@ver]` | `port uninstall -- name` | `port installed` | `port search --line -- q` | `port sync` | separate `@ver` arg |
| `FreeBsdPkg` | `pkg` | `pkg install [-y] -- name` | `pkg delete [-y] -- name` | `pkg query '%n\t%v'` | `pkg search -i -q -S name -- q` | `pkg update` | rejected (`InvalidVersion`) |
| `FreeBsdPorts` | `make` (`pkg` for queries) | `make -C /usr/ports/<origin> [BATCH=yes] install clean` | `make -C /usr/ports/<origin> deinstall` | `pkg info -ao` | `make -C /usr/ports -- quicksearch key=<q>` | `pkg update` (see note) | rejected (`InvalidVersion`) |
| `Pkgin` | `pkgin` | `pkgin [-y] install name` | `pkgin [-y] remove name` | `pkgin list` | `pkgin search q` | `pkgin [-y] update` | rejected (`InvalidVersion`) |

Notes per backend:

- **Brew** installs formulae (`--formula` on install/remove/list, so a
  cask sharing a token can never be installed or uninstalled by
  accident); casks (`brew install --cask`) have no `InstallOptions`
  mapping and are deliberately not guessed. `brew list --versions`
  reports the first listed version per package and skips
  `Warning:`/`Error:` diagnostic lines. Plain `brew search` prints bare
  tokens (no versions/descriptions), so search entries carry empty
  version/description, only the `==> Formulae` section is reported
  (`==> Casks` tokens are excluded), and multi-word diagnostic lines
  are skipped.
- **MacPorts**: `update_command` is `port sync` (tree refresh only). The
  heavier `port selfupdate` is the separate explicit operation
  `MacPorts.selfupdate_command()` / `MacPorts.selfupdate()`, mirroring the
  Rust backend. Pseudo-port names (`all`, `installed`, `leaves`,
  `outdated`, `uninstalled`, `active`, `inactive`, `requested`,
  `unrequested`, `obsolete`, `current` — case-insensitive) are rejected
  by `MacPorts.install`/`MacPorts.remove` with `InvalidPackageName`
  before any command runs, so `port uninstall -- all` can never execute
  through this backend.
- **FreeBSD `pkg` search** follows `pkg-search(8)` exactly
  (`-i -q -S name --`): results are upstream regex matches preserved
  verbatim, split at the last `-` (versions never contain `-`; names like
  `py311-pip` may). Exit `1` with empty stdout *and* stderr is the upstream
  no-match result and returns an empty list. Live verification on a FreeBSD
  host is deferred to a BSD runner (the Rust crate documents the same).
- **FreeBSD Ports** names are origins (`category/port`); the ports dir is
  the fixed `/usr/ports`, and `FreeBsdPorts.install`/`remove` reject any
  name that is not exactly two safe segments (no traversal, no leading
  `-`/`.`). (`is_available` still checks only `make` on `PATH`, not
  `pkg` or the tree, so facade detection is unchanged.)
  `update_command` is `pkg update`: a ports tree is
  refreshed externally (svn/git), and there is no tree-refresh make target,
  so the catalog refresh is the honest source-update operation. Quicksearch
  parsing reads `Port:`/`Info:` fields, splitting fields at the first `:`
  only (`Path:` is ignored; a `SearchEntry` has no path field). List and
  search split name/version at the last `-` with no digit requirement, so
  rows like `foo-g20240101` are reported consistently by both.
- **Pkgin `update` is an index refresh only** (`pkgin [-y] update`),
  matching the other backends' source updates. Upstream `pkgin upgrade`
  ignores package operands and upgrades the whole system, so the bulk
  operations are exposed separately and explicitly:
  `Pkgin.upgrade_all_command`/`upgrade_all` (`pkgin [-y] upgrade`) and
  `Pkgin.full_upgrade_command`/`full_upgrade` (`pkgin [-y] full-upgrade`).
  `Pkgin.search` also treats a non-zero exit carrying a `No results`
  message (stdout or stderr, any case) as an empty result, not an error.

## Parsers

`parse_list_output` / `parse_search_output` are pure text → record functions
(core `InstalledPackage` / `SearchEntry`). They report every data row the
tool printed, skipping only blank lines, documented headers/empty-result
messages (`No ports are installed.`, `No match for ...`, `No results`),
diagnostic lines (Brew `Warning:`/`Error:`), and rows with an empty name
or version. Highlights: MacPorts strips the leading `@` from versions and
reads both tab-separated `--line` rows (split on the raw line, so a
leading tab cannot shift columns) and whitespace fallbacks; FreeBSD `pkg`
list splits tab rows at the first two tabs only, so a third column keeps
any further tabs and is reported as `source`, with a
`name-version`/`name version` fallback; pkgin search drops the
`=`/`<`/`>` comparison marker before the description, including when no
description follows it.

## Develop

```sh
blood test lib/ospm/unix
blood check lib/ospm/unix
blood lint lib/ospm/unix
```

Tests cover every builder's exact argv (including Brew's never-elevate
rule, `--formula` pinning, MacPorts' separate `@version` argument, the
FreeBSD `pkg search` argument order, and `pkgin update` vs the explicit
bulk upgrades), safety-environment entries, search-query and
backend name/version validation (including pseudo-port and pinned-version
rejection at execution), parser fixtures for every fixed edge case,
`is_available` on `MemFs` + `Env.Test`, and execution helpers under
`std.sys.Process.Test`.
