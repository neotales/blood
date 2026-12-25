# neotales.ospm (Blood)

The unified facade over every `neotales.ospm.*` backend: one `Manager`
enum covering all 15 system package managers (Linux, macOS/Unix, and
Windows) and all 17 language-tool backends, with host detection on top.
A Blood-side unified facade over the
[`rs-ospm`](https://github.com/neotales/rs-ospm) workspace backends.
Note the shape differs from the Rust layout: `rs-ospm`'s
`neotales-ospm` crate is only a feature-gated re-export of its
backend crates, while this package adds the unified `Manager`
dispatch enum, `HostOs` families, and `detect_*` probing that the
Rust workspace does not have. Built on the validated types in
`neotales.ospm.core`
and structured process execution in `neotales.exec`. No shell is ever
involved: every operation delegates to the owning backend, which
builds a `neotales.exec.Command` argv vector from a validated
`PackageName`/`PackageRef`, and every failure surfaces as a sanitized
`neotales.ospm.core.OspmError`.

## Install

This package lives at `lib/ospm/facade` in the `neotales/blood`
workspace (picked up automatically by the root `workspace.blood`
`members: ["lib/**"]`) and depends on the four ospm backend packages
it dispatches to (plus `neotales.exec`; `neotales.ospm.archives` is
deliberately not a dependency — no `Manager` maps to it):

```blood
Package {
    name: "neotales.ospm",
    deps: [
        Dep { name: "neotales.ospm.core" }
        Dep { name: "neotales.ospm.linux" }
        Dep { name: "neotales.ospm.unix" }
        Dep { name: "neotales.ospm.windows" }
        Dep { name: "neotales.ospm.lang_tools" }
        Dep { name: "neotales.exec" }
    ]
}
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.` / `neotales.ospm.core.` prefixes. All examples are
verified against Blood 0.0.19 (`blood check` / `blood test` /
`blood lint` on this package pass with 0 errors and 0 lint findings).

## Architecture

| Package | Path | Role |
| --- | --- | --- |
| `neotales.ospm` | `lib/ospm/facade/` | This facade: unified `Manager` dispatch + host detection |
| `neotales.ospm.core` | `lib/ospm/core/` | Validated `PackageName`/`VersionSpec`/`PackageRef`, `InstallOptions`/`RemoveOptions`, `ManagerKind`, sanitized `OspmError`, HTTPS URL/host validation |
| `neotales.ospm.linux` | `lib/ospm/linux/` | Linux CLI backends: `Apt`, `Pacman`, `Dnf`, `Yum`, `Apk`, `Zypper`, `Flatpak` |
| `neotales.ospm.unix` | `lib/ospm/unix/` | macOS/BSD backends: `Brew`, `MacPorts`, `FreeBsdPkg`, `FreeBsdPorts`, `Pkgin` |
| `neotales.ospm.windows` | `lib/ospm/windows/` | Windows backends: `Winget`, `Chocolatey`, `Scoop` (plus `WinInstaller`) |
| `neotales.ospm.lang_tools` | `lib/ospm/lang_tools/` | 17 language-tool backends behind the `LangTool` enum |
| `neotales.ospm.archives` | `lib/ospm/archives/` | Checksum parsing/verification, archive-format detection, member-path safety, validated release download recipes (not a facade dependency — see below) |

The facade owns no package-manager logic of its own. Each `Manager`
operation is a delegation match to exactly one backend entry point,
so exact argv shapes, elevation rules (`sudo --` only on explicit
opt-in where the backend supports it), timeout handling, parsers,
and error sanitization stay defined — and tested — in the backend
packages. Reach for a backend package directly when you need its
extra surface (per-package `upgrade`, parsers); reach for the
facade when the manager is a runtime choice (detected host
managers, a config string mapped through `ManagerKind`). The
facade's `search`/`update` dispatch covers every system backend;
what "update" means is each backend's own (an index refresh for
most, a full upgrade for three — see `update_command` below).

Timeouts: `InstallOptions.timeout_ms: 0` (and the `RemoveOptions`
twin) means "the backend's default timeout" — since the backend
hardening that is a bounded 300 s on every backend, including the
`list`/`search` commands, which carry that default even though they
take no options. (Before hardening, `0` disabled the timeout
entirely; that behavior is gone.)

No `Manager` variant maps to `neotales.ospm.archives`, and the
facade package does not depend on it: `ManagerKind.Archive` is a
verified local/remote archive, not a package manager, so
`Manager.from_kind(ManagerKind.Archive)` is `.None` and archive
recipes are used through `neotales.ospm.archives` directly. Cargo,
`cargo-binstall`, Aqua, and friends stay backend-level concerns,
exactly as in `rs-ospm`.

## The `Manager` enum

32 variants, named exactly like their `neotales.ospm.core.ManagerKind`
counterparts, in `ManagerKind.all()` order minus `Archive`:

| Group | Managers (name → program) |
| --- | --- |
| Linux (`neotales.ospm.linux`) | `Apt` apt → `apt-get`, `Pacman` pacman → `pacman`, `Dnf` dnf → `dnf`, `Yum` yum → `yum`, `Apk` apk → `apk`, `Zypper` zypper → `zypper`, `Flatpak` flatpak → `flatpak` |
| Unix/macOS/BSD (`neotales.ospm.unix`) | `Brew` brew → `brew`, `MacPorts` macports → `port`, `FreeBsdPkg` freebsd-pkg → `pkg`, `FreeBsdPorts` freebsd-ports → `make`, `Pkgin` pkgin → `pkgin` |
| Windows (`neotales.ospm.windows`) | `Winget` winget → `winget`, `Chocolatey` chocolatey → `choco`, `Scoop` scoop → `scoop` |
| Language tools (`neotales.ospm.lang_tools`) | `Cargo` cargo, `Uv` uv, `Pipx` pipx, `Npm` npm, `Pnpm` pnpm, `Bun` bun, `Deno` deno, `Go` go, `Dotnet` dotnet, `Gem` gem, `Composer` composer, `Cabal` cabal, `Luarocks` luarocks, `Jbang` jbang, `Mint` mint, `Mix` mix, `Rv` rv (program == name for every language tool) |

## Examples

**Build the exact command, then run it.** Builders return a
`neotales.exec.Command` and nothing executes until `install` /
`remove` / `list` / `search` / `update` (or your own `.run()`) is
called. The system builders cannot fail; the language-tool builders
additionally enforce their CLI shape rules (Go needs a version and
a dotted first module element, Mint needs an `owner/repo` name,
Cabal versions must be dotted-numeric), so the unified builders
declare `fails { neotales.ospm.core.OspmError }` and propagate those
errors.

**Search and update.** Every system manager (Linux, Unix, Windows)
also dispatches `search_command(query)` / `search(query)` and
`update_command(opts)` / `update(opts)` to its backend. There is no
`UpdateOptions` type in `neotales.ospm.core`: every backend's
`update` takes `InstallOptions`, so the facade does too. The
Blood language-tool backends have no search or update command at
all, so their arms fail with `OspmError.NotAvailable` before
anything runs — note this is narrower than `rs-ospm/lang-tools`,
where several tools (cargo, npm, gem, …) do implement search and
per-tool update; those stay backend-level in Rust and are simply
absent here.

"What `update` means" is the one place the uniform signature hides
two operations, so ask first: `Manager.update_behavior()` returns
`UpdateBehavior.RefreshSources` (index refresh only —
`apt-get update`, `dnf makecache`, `port sync`, `pkgin update`,
`winget source update`, …; twelve managers), `FullUpgrade`
(`pacman -Syu`, `choco upgrade all`, and `scoop update`, which
updates Scoop itself plus every installed app; three managers), or
`Unsupported` (the 17 language tools). `Pkgin` is a refresh: its
backend now runs `pkgin update`, never `pkgin -y upgrade` (that
bulk operation lives on the `neotales.ospm.unix.Pkgin` backend as
`upgrade_all`). Capability predicates — `is_system()`,
`is_lang_tool()`, `supports_search()`, `supports_update()`,
`supports_remove()`, `supports_list()`, and `to_lang_tool()` —
answer the same questions statically, without matching
`NotAvailable` errors.

```blood
pub fn apt_search_cmd() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Apt.search_command("curl")?
}
// program() == "apt-cache"
// get_args() == ["search", "--", "curl"]

pub fn apt_update() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Apt.update(neotales.ospm.core.InstallOptions.new())?
}
// runs: apt-get update

pub fn cargo_search_cmd() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    neotales.ospm.Manager.Cargo.search_command("curl")?
}
// fails with OspmError.NotAvailable (language tools cannot search)
```

```blood
pub fn curl_cmd() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
    neotales.ospm.Manager.Apt.install_command(pkg, neotales.ospm.core.InstallOptions.new())?
}
// program() == "apt-get"
// get_args() == ["install", "-y", "--", "curl=8.5.0"]

pub fn ripgrep_cmd() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ripgrep", .Some("14.1.0"))?
    neotales.ospm.Manager.Cargo.install_command(pkg, neotales.ospm.core.InstallOptions.new())?
}
// program() == "cargo"
// get_args() == ["install", "--version", "14.1.0", "--", "ripgrep"]

pub fn install_ruff() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ruff", .Some("0.4.0"))?
    neotales.ospm.Manager.Uv.install(pkg, neotales.ospm.core.InstallOptions { force: true })?
}
// runs: uv tool install --force -- ruff==0.4.0
```

**Convert between `Manager` and `ManagerKind`.** `kind()` /
`from_kind()` round-trip every manager; `Archive` is the only kind
with no manager. `name()` is the canonical lowercase manager name
(`ManagerKind.as_str()`), while `program()` is the executable the
backend actually invokes.

```blood
assert neotales.ospm.Manager.all().len() == 32u64
assert neotales.ospm.Manager.Apt.name() == "apt"
assert neotales.ospm.Manager.Apt.program() == "apt-get"
assert neotales.ospm.Manager.FreeBsdPorts.name() == "freebsd-ports"
assert neotales.ospm.Manager.FreeBsdPorts.program() == "make"
assert neotales.ospm.Manager.Cargo.kind() == neotales.ospm.core.ManagerKind.Cargo
assert neotales.ospm.Manager.from_kind(neotales.ospm.core.ManagerKind.Archive) == .None
```

**Unavailable operations fail honestly.** Cabal and Go have no
uninstall command, Cabal/Deno/Go have no listing command, and every
language tool (all 17) has no search or update command, so those
facade calls fail with `OspmError.NotAvailable` (propagated from
`neotales.ospm.lang_tools`, or raised directly for search/update)
instead of fabricating a command. The tests pin this by mapping
each `OspmError` variant to a numeric code (`NotAvailable` = 5) and
asserting `Manager.Cabal.list_command()`,
`Manager.Deno.list_command()`, `Manager.Go.list_command()`,
`Manager.Cabal.remove_command(...)`,
`Manager.Go.remove_command(...)`, and `search_command` /
`update_command` / `search` / `update` for every language tool all
produce it.

**Detect what this host offers.** Detection reads `PATH` from
`Env` once per call, splits it once (and validates `PATHEXT` once on
Windows), and probes every candidate through that one
`neotales.exec.PathFinder` — the same resolution
`Manager.is_available` performs per manager, without re-reading the
environment per candidate. `detect_primary_system_manager()`
short-circuits at the first hit instead of probing (and allocating)
the whole list. The `*_on(os)` entry points take their family
explicitly, so under `std.sys.Env.Test` + `std.sys.MemFs` their
outcome depends only on the seeded test environment — never on the
host `PATH` or build target (the no-suffix `detect_*` wrappers add
the compile-time `HostOs.current()` family). Detection trusts the
configured `PATH`: entries are used as written (relative entries
resolve relative to the current directory, as in
`neotales.exec.which`), so keep untrusted directories off `PATH`:

```blood
pub fn primary() -> Option<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_primary_system_manager()
}

pub fn offered() -> Vec<neotales.ospm.Manager> needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.detect_all()
}
```

System detection is family-filtered (see `HostOs` below): Linux
probes `apt`/`dnf`/`yum`/`pacman`/`apk`/`zypper`/`flatpak` in that
priority order, macOS probes `brew`/`macports`, Windows probes
`winget`/`chocolatey`/`scoop`, FreeBSD probes
`freebsd-pkg`/`freebsd-ports`, and NetBSD probes `pkgin`.
`detect_primary_system_manager()` is the first (highest-priority)
hit. `detect_lang_tools()` probes all 17 language tools in
`LangTool.all()` order, regardless of host family.
`detect_all()` is the system hits followed by the language-tool hits.

On Linux there is one refinement, applied before probing: when
`/etc/os-release` is readable through the provided `Fs`, its `ID`
(falling back to the space-separated `ID_LIKE` tokens, in order)
promotes the owning distro family's manager to the front of the
candidate list — so an Arch host that happens to carry `dnf`
tooling reports `Pacman` primary, and a derivative with
`ID_LIKE=rhel` reports `Dnf`. A missing/unreadable file or an
unrecognized distro leaves the deterministic order above untouched;
the hint only ever reorders candidates that are already in the
Linux list, never adds one.

## Host detection and `HostOs`

Blood's `std.os.target()` (v0.0.19) distinguishes only Linux, macOS,
Windows, and WASM, so the facade's `HostOs` mirrors those four and
adds `FreeBsd`/`NetBsd` for the BSD candidate lists:

- `HostOs.current()` maps `std.os.target()`: Linux → `Linux`,
  MacOs → `MacOs`, Windows → `Windows`, Wasm → `Other` (probes no
  system managers).
- `detect_system_managers_on(os)`, `detect_primary_system_manager_on(os)`,
  and `detect_all_on(os)` probe an explicit family. These are the
  testable cores of their no-suffix counterparts — and the only
  way to reach the BSD lists until Blood gains BSD targets: on a
  BSD host (or in a test), `detect_system_managers_on(HostOs.FreeBsd)`
  probes `freebsd-pkg`/`freebsd-ports` through the same `PATH`
  resolution as every other family.

Note the FreeBSD Ports availability check inherited from its
backend is "`make` is on `PATH`", which is exactly why probing is
family-filtered: unfiltered probing would report `FreeBsdPorts` on
any developer machine with a compiler toolchain.

## API overview

- `Manager` (32 variants, `Copy` + `Eq`):
  - `kind()` → `neotales.ospm.core.ManagerKind`
  - `name()` → canonical lowercase name (`"apt"`, `"freebsd-pkg"`, ...)
  - `program()` → executable invoked by the backend (`"apt-get"`, `"port"`, ...)
  - `from_kind(kind)` → `Option<Manager>` (`.None` only for `Archive`)
  - `all()` → every manager, in declaration order
  - `is_available()` (`needs { std.sys.Env, std.sys.Fs }`) → backend program found on `PATH`
  - `is_system()` / `is_lang_tool()` → the 15 system managers vs the 17 language tools
  - `supports_search()` / `supports_update()` → system managers only
  - `supports_remove()` → all but `Cabal`/`Go`; `supports_list()` → all but `Cabal`/`Deno`/`Go`
  - `update_behavior()` → `UpdateBehavior` (`RefreshSources` ×12, `FullUpgrade` ×3, `Unsupported` ×17)
  - `to_lang_tool()` → `Option<LangTool>` (`.None` for system managers)
- `UpdateBehavior` (`Copy` + `Eq`): `RefreshSources` | `FullUpgrade` | `Unsupported`
- Builders (pure — nothing runs; all
  `-> neotales.exec.Command fails { neotales.ospm.core.OspmError }`):
  - `install_command(pkg: PackageRef, opts: InstallOptions)`
  - `remove_command(name: PackageName, opts: RemoveOptions)`
  - `list_command()`
  - `search_command(query: str)` (system managers only; language
    tools fail `NotAvailable`)
  - `update_command(opts: InstallOptions)` (system managers only;
    language tools fail `NotAvailable`)
- Execution (all `needs { std.sys.Process } fails { OspmError }`,
  delegating to the backend's own helpers and their error mapping):
  `install(pkg, opts) -> ()`, `remove(name, opts) -> ()`,
  `list() -> Vec<InstalledPackage>`,
  `search(query) -> Vec<SearchEntry>` (system managers only),
  `update(opts: InstallOptions) -> ()` (system managers only)
- Detection (all `needs { std.sys.Env, std.sys.Fs }`):
  - `detect_system_managers()` / `detect_system_managers_on(os: HostOs)`
  - `detect_primary_system_manager()` / `detect_primary_system_manager_on(os)` → `Option<Manager>` (short-circuits at the first hit)
  - `detect_lang_tools()`
  - `detect_all()` / `detect_all_on(os)`
  - `HostOs.current()` → `HostOs` for this build target

## Develop

```sh
blood test lib/ospm/facade
blood check lib/ospm/facade
blood lint lib/ospm/facade
```

Tests cover `kind`/`from_kind` round-trips and `program()` for all
32 managers against their owning backends (and that `Archive` alone
has no manager), the capability predicates and `update_behavior()`
partition, exact command dispatch for all 32 managers — pinned
literals for the hardened argv (`Brew --formula`, `Pkgin update`,
`Winget --disable-interactivity`) plus arg-for-arg equality with
each owning backend for install/remove/list (all 32) and
search/update (all 15 system managers), including rich-option
forwarding (`allow_elevated`, `force`, `global`, `purge`,
`timeout_ms`) and propagated validation failures (Go/Mint builders,
Pkgin pinned-version install) — execution delegation for every
manager under `std.sys.Process.Test` (run codes match builder codes,
including `NotAvailable` for Cabal/Deno/Go listing, Cabal/Go
removal, and search/update on all 17 language tools), and
deterministic detection of every host family (full seven-manager
Linux priority order, primary short-circuit, `/etc/os-release`
distro-hint reordering) and the language tools under
`std.sys.MemFs` + `std.sys.Env.Test` with a seeded `/bin`, using the
explicit `*_on(os)` entry points rather than host-guarded skips.
