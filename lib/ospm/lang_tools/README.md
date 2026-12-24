# neotales.ospm.lang_tools (Blood)

Seventeen programming-language tool CLI backends — `bun`, `cabal`,
`cargo`, `composer`, `deno`, `dotnet`, `gem`, `go`, `jbang`,
`luarocks`, `mint`, `mix`, `npm`, `pipx`, `pnpm`, `rv`, and `uv` —
behind one `LangTool` enum. A Blood port of
[`rs-ospm`'s lang-tools crate](https://github.com/neotales/rs-ospm/tree/dev/lang-tools),
built on `neotales.ospm.core` (validated `PackageName`/`VersionSpec`,
`InstallOptions`/`RemoveOptions`, `OspmError`) and `neotales.exec`
(structured argv, no shell started by this package; note that on
Windows several of these tools ship as `.cmd`/`.bat` shims that are
entered through `cmd.exe`, so builders reject Windows batch
metacharacters in every name and version on every platform).
Commands are built as owned argv vectors, run only when the caller
executes them, and fail with the shared `OspmError` (a missing
program is `NotAvailable`; a non-zero exit is a sanitized
`CommandFailed` whose stderr has URL credentials redacted and
terminal escapes stripped). Every command is always bounded by a
timeout: `timeout_ms: 0` resolves to `LangTool`'s
`DEFAULT_TIMEOUT_MS` (300 s), including listings — no caller-supplied
`0` ever means an unbounded wait.

## Install

This package lives at `lib/ospm/lang_tools` in the `neotales/blood`
workspace:

```sh
blood pkg add github:neotales/blood --path lib/ospm/lang_tools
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
values, and each builder then enforces its own CLI's identifier
grammar before anything is placed on an argv: a leading `-`,
whitespace, NUL, and shell metacharacters are rejected at
construction, builders add the `--` separator wherever the tool
supports it, and the per-backend rules below reject everything the
core types deliberately leave open. In particular:

- JavaScript tools (bun, npm, pnpm) are registry-only: names must be
  `name` or `@scope/name` in the npm alphabet, so `github:…`,
  `file:…`, `owner/repo` shorthand, and URL versions never install.
  Bun and pnpm additionally require complete semver versions and pass
  `--exact` / `--save-exact` when versioned.
- Deno derives its `--name` executable through a checked derivation
  (first byte `[A-Za-z0-9_]`, rest `[A-Za-z0-9_+-]`, no dots, no
  Windows device names): `jsr:--allow-all`, `foo/bar:-f`,
  `npm:CON`, and `npm:tool.one` are refused as `InvalidPackageName`
  instead of injecting a flag. Scoped forms that a `PackageRef`
  cannot spell (`jsr:@std/cli`, `npm:@scope/tool`) are available
  through the raw-specifier builder `LangTool.deno_install_command`.
- Go needs a version (`go install <module>@<ver>`) in canonical
  `v`-semver form and a module path with a dotted lowercase first
  element and valid per-element rules (no `...`, no Windows reserved
  or `~<digits>` short-name elements).
- Cabal versions must be dotted-numeric with non-empty digit
  segments (`1`, `0.35.2`); `.`, `..`, `1..2`, `.1`, and `1.` fail.
- Mint names must be `owner/repo` slugs and versions carry no `@`.
- Composer names must be lowercase `vendor/package`; a bare name
  fails, and a `:constraint` still attached is rejected on remove.
- Every version is ASCII-only and free of Windows batch
  metacharacters (`& | < > ^ % ! " \` ; , ( ) $ ' { } * ?`) on every
  platform (fail-closed — pin exact versions rather than ranges
  using those characters), and may not contain `/`, `:`, or `\`, so
  no version can become a URL or a path. A fullwidth `－` fails the
  ASCII gate exactly like a real `-` would be refused.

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
one exists; the run is always bounded, `opts.timeout_ms = 0` meaning
the 300 s default):

| Tool | Command |
| --- | --- |
| Bun | `bun add --global [--exact] -- name[@ver]` |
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
| Pnpm | `pnpm add --global [--save-exact] -- name[@ver]` |
| Rv | `rv tool install -- name[@ver]` |
| Uv | `uv tool install [--force] -- name[==ver]` |

Gem deliberately takes no `--`: RubyGems would read it as the start
of native-extension build arguments, not an option terminator, so
the strict name/version grammar above is what protects that operand.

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
inherited environment is used unchanged (list parsers strip ANSI
escapes themselves instead). Mutating runs discard stdout; only
stderr is captured.

`LangTool.list` runs the list command and parses the output with
the parser for the format that tool actually emits — JSON for bun,
composer, npm, pipx, pnpm, and rv, and the documented text/table
form for cargo, dotnet, gem, jbang, luarocks, mint, mix, and uv —
into `InstalledPackage` records (`source` = program). Stdout is
decoded as strict UTF-8 (invalid bytes fail `ParseError`), ANSI
escapes and control characters are stripped before parsing, and
malformed JSON or malformed strict records fail `ParseError`
rather than yielding invented packages. The same parsers are
available without running anything as
`LangTool.parse_list_output(tool, text)` (and
`LangTool.parse_list_bytes(tool, bytes)` for raw bytes).

## API overview

- `LangTool` (17 variants, `Copy`): `program()` / `as_str()` (the
  canonical lowercase executable name), `manager_kind()`,
  `from_manager_kind(kind) -> Option<LangTool>`, `all()`,
  `is_available()` (`needs { std.sys.Env, std.sys.Fs }`, via
  `neotales.exec.which`), `is_installed(name)` (via `list`, with
  PEP 503 comparison for pipx/uv and case-insensitive comparison
  for dotnet/luarocks).
- `DEFAULT_TIMEOUT_MS` (300 000): the timeout applied whenever a
  caller passes `timeout_ms: 0`.
- Builders (all `-> neotales.exec.Command fails { OspmError }`,
  pure — nothing runs):
  - `install_command(tool, pkg: PackageRef, opts: InstallOptions)`
  - `remove_command(tool, name: PackageName, opts: RemoveOptions)`
  - `list_command(tool)`, `list_command_with_timeout(tool, timeout_ms)`
  - `deno_install_command(specifier: str, opts)` — raw Deno
    specifiers a `PackageRef` cannot spell (`jsr:@scope/pkg`,
    `npm:@scope/pkg`, each with optional `@version`).
- Parsing (pure, `fails { OspmError }`): `parse_list_output(tool,
  text)`, `parse_list_bytes(tool, bytes)`.
- Execution (all `needs { std.sys.Process } fails { OspmError }`):
  `install(tool, pkg, opts) -> ()`, `remove(tool, name, opts) -> ()`,
  `deno_install(specifier, opts) -> ()`,
  `list(tool) -> Vec<InstalledPackage>`,
  `list_with_timeout(tool, timeout_ms)`. `ExecError` mapping:
  `NotFound → NotAvailable`, `NonZeroExit → CommandFailed`
  (sanitized, bounded-prefix stderr),
  `Timeout → CommandFailed(-1, "timed out")`,
  `Utf8Error → ParseError`, everything else (`SpawnFailed`,
  `InvalidCommand`, pipe `IoError`, `EmptyPipeline`) `IoError`.

## Develop

```sh
blood test lib/ospm/lang_tools
blood check lib/ospm/lang_tools
blood lint lib/ospm/lang_tools
```
