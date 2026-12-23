# neotales.ospm.lang_tools (Blood)

Seventeen programming-language tool CLI backends — `bun`, `cabal`,
`cargo`, `composer`, `deno`, `dotnet`, `gem`, `go`, `jbang`,
`luarocks`, `mint`, `mix`, `npm`, `pipx`, `pnpm`, `rv`, and `uv` —
behind one `LangTool` enum. A Blood port of
[`rs-ospm`'s lang-tools crate](https://github.com/neotales/rs-ospm/tree/dev/lang-tools),
built on `neotales.ospm.core` (validated `PackageName`/`VersionSpec`,
`InstallOptions`/`RemoveOptions`, `OspmError`) and `neotales.exec`
(`Command`, no shell anywhere in the chain). Commands are built as
owned argv vectors, run only when the caller executes them, and fail
with the shared `OspmError` (a missing program is `NotAvailable`; a
non-zero exit is a sanitized `CommandFailed` whose stderr has URL
credentials redacted and terminal escapes stripped).

## Install

This package lives at `lib/ospm/lang_tools` in the `neotales/blood`
workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/ospm/lang_tools
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.lang_tools.` / `neotales.ospm.core.` prefixes.

## Examples

**Build the exact command, then run it.** Builders return a
`neotales.exec.Command` and nothing executes until `install` /
`remove` / `list` (or your own `.run()`) is called.

```blood
pub fn ripgrep_cmd() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ripgrep", .Some("14.1.0"))?
    neotales.ospm.lang_tools.LangTool.Cargo.install_command(
        pkg, neotales.ospm.core.InstallOptions.new())
}
// program() == "cargo"
// get_args() == ["install", "--version", "14.1.0", "--", "ripgrep"]

pub fn install_ruff() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("ruff", .Some("0.4.0"))?
    neotales.ospm.lang_tools.LangTool.Uv.install(
        pkg, neotales.ospm.core.InstallOptions { force: true })
}
// runs: uv tool install --force -- ruff==0.4.0
```

**Every backend, one enum.** `LangTool.all()` enumerates all 17;
`program()` is the executable resolved on `PATH`;
`manager_kind()` / `from_manager_kind()` convert to and from
`neotales.ospm.core.ManagerKind`; `is_available()` looks the program
up with `neotales.exec.which`.

```blood
assert neotales.ospm.lang_tools.LangTool.all().len() == 17u64
assert neotales.ospm.lang_tools.LangTool.Mint.program() == "mint"
assert neotales.ospm.lang_tools.LangTool.Dotnet.manager_kind()
    == neotales.ospm.core.ManagerKind.Dotnet
```

**Flag injection cannot reach a command line.** Names and versions
enter builders only as core-validated `PackageName` / `VersionSpec`
values: a leading `-`, whitespace, NUL, and shell metacharacters are
rejected at construction, and builders add the `--` separator
wherever the tool supports it. Shape rules the CLIs themselves
impose are enforced too: Go needs a version (`go install
<module>@<ver>`) and a dotted first module element; Cabal versions
must be dotted-numeric (`hpack-0.35.2`); Mint names must be
`owner/repo` slugs; a Composer name already carrying `:constraint`
may not also take a version.

**Unavailable operations fail honestly.** Cabal has no uninstall
command and Go has neither uninstall nor an installed-tools listing;
Deno exposes its bin directory rather than a listing command, so
Cabal/Deno/Go `list_command` — and Cabal/Go `remove_command` — fail
with `OspmError.NotAvailable` instead of fabricating a command
(matching the Rust backends, where Cabal's `List` scans its install
directory and Go implements install only).

## Exact CLI shapes

Install (`LangTool.install_command(pkg, opts)`; `name`/`ver` are the
validated texts; `opts.force` adds the tool's own force flag where
one exists; `opts.timeout_ms != 0` bounds the run):

| Tool | Command |
| --- | --- |
| Bun | `bun add --global -- name[@ver]` |
| Cabal | `cabal install [--overwrite-policy=always] -- name[-ver]` |
| Cargo | `cargo install [--version ver] [--force] -- name` |
| Composer | `composer global require --no-interaction -- name[:ver]` |
| Deno | `deno install --global --name <exe> [--force] -- name[@ver]` |
| Dotnet | `dotnet tool install --global [--version ver] -- name` |
| Gem | `gem install --no-document [-v ver] name` |
| Go | `go install -- name@ver` (version required) |
| Jbang | `jbang app install [--force] -- name[@ver]` |
| Luarocks | `luarocks install -- name [ver]` |
| Mint | `mint install -- owner/repo[@ver]` |
| Mix | `mix escript.install hex [--force] -- name [ver]` |
| Npm | `npm install --global --no-audit --no-fund --progress=false --ignore-scripts -- name[@ver]` |
| Pipx | `pipx install [--force] -- name[==ver]` |
| Pnpm | `pnpm add --global -- name[@ver]` |
| Rv | `rv tool install -- name[@ver]` |
| Uv | `uv tool install [--force] -- name[==ver]` |

Remove (`LangTool.remove_command(name, opts)`):

| Tool | Command |
| --- | --- |
| Bun | `bun remove --global -- name` |
| Cabal | — (`NotAvailable`) |
| Cargo | `cargo uninstall -- name` |
| Composer | `composer global remove --no-interaction -- name` |
| Deno | `deno uninstall --global -- name` |
| Dotnet | `dotnet tool uninstall --global -- name` |
| Gem | `gem uninstall --all --executables name` |
| Go | — (`NotAvailable`) |
| Jbang | `jbang app uninstall -- name` |
| Luarocks | `luarocks remove -- name` |
| Mint | `mint uninstall -- name` |
| Mix | `mix escript.uninstall -- name` |
| Npm | `npm uninstall --global --no-audit --no-fund --progress=false -- name` |
| Pipx | `pipx uninstall -- name` |
| Pnpm | `pnpm remove --global -- name` |
| Rv | `rv tool uninstall -- name` |
| Uv | `uv tool uninstall -- name` |

List (`LangTool.list_command()`):

| Tool | Command |
| --- | --- |
| Bun | `bun pm pkg get --global` |
| Cabal | — (`NotAvailable`) |
| Cargo | `cargo install --list` |
| Composer | `composer global show --format=json --no-interaction` |
| Deno | — (`NotAvailable`) |
| Dotnet | `dotnet tool list --global` |
| Gem | `gem list --local` |
| Go | — (`NotAvailable`) |
| Jbang | `jbang app list` |
| Luarocks | `luarocks list --porcelain` |
| Mint | `mint list` |
| Mix | `mix escript` |
| Npm | `npm ls --global --json --depth=0` |
| Pipx | `pipx list --json` |
| Pnpm | `pnpm list --global --depth 0 --json` |
| Rv | `rv tool list --format json` |
| Uv | `uv tool list` |

Options notes: `InstallOptions.global` and `allow_elevated` never
change a command — every backend here installs globally by
construction and nothing is elevated automatically. Interactivity
is suppressed through each tool's own flags (composer's
`--no-interaction`, npm's `--ignore-scripts`, …). `RemoveOptions`
has no force field, so `--force` is never added to a removal;
`purge` has no analogue in these CLIs and is ignored. Builders set
no environment variables: `neotales.exec.Command` environment is an
exact-replacement list, so setting `LC_ALL`/`NO_COLOR` the way the
Rust backends do would strip the child's `PATH`/`HOME` — the
inherited environment is used unchanged.

`LangTool.list` runs the list command and parses output lines into
`InstalledPackage` records (first token = name, second = version,
`source` = program). Backends whose list command emits JSON (bun,
composer, npm, pipx, pnpm, rv) are only partially represented by
that line parser — run `list_command` yourself and parse the
captured output when you need the structured form.

## API overview

- `LangTool` (17 variants, `Copy`): `program()` / `as_str()` (the
  canonical lowercase executable name), `manager_kind()`,
  `from_manager_kind(kind) -> Option<LangTool>`, `all()`,
  `is_available()` (`needs { std.sys.Env, std.sys.Fs }`, via
  `neotales.exec.which`).
- Builders (all `-> neotales.exec.Command fails { OspmError }`,
  pure — nothing runs):
  - `install_command(tool, pkg: PackageRef, opts: InstallOptions)`
  - `remove_command(tool, name: PackageName, opts: RemoveOptions)`
  - `list_command(tool)`
- Execution (all `needs { std.sys.Process } fails { OspmError }`):
  `install(tool, pkg, opts) -> ()`, `remove(tool, name, opts) -> ()`,
  `list(tool) -> Vec<InstalledPackage>`. `ExecError` mapping:
  `NotFound → NotAvailable`, `NonZeroExit → CommandFailed`
  (sanitized stderr), everything else `IoError`.

## Develop

```sh
blood test lib/ospm/lang_tools
blood check lib/ospm/lang_tools
blood lint lib/ospm/lang_tools
```
