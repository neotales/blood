# neotales.ospm.windows (Blood)

Windows package-manager CLI backends — `winget`, Chocolatey (`choco`), and
Scoop — plus silent local-installer orchestration for MSI, MSIX/AppX, NSIS,
and Inno Setup. Built on the validated types in `neotales.ospm.core` and
structured process execution in `neotales.exec`. A Blood port of the CLI
backends and installer planning in
[`rs-ospm`'s windows crate](https://github.com/neotales/rs-ospm/tree/dev/windows).
No shell is ever invoked by this package (see the Scoop/Chocolatey shim note
under Safety); the one composed command string is the MSIX PowerShell
`-Command` argument, whose path operand is Base64-encoded rather than
interpolated.

## Install

This package lives at `lib/ospm/windows` in the `neotales/blood` workspace
and depends on `neotales.ospm.core` and `neotales.exec`:

```blood
Package {
    name: "neotales.ospm.windows"
    deps: [
        Dep { name: "neotales.ospm.core" }
        Dep { name: "neotales.exec" }
    ]
}
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.windows.` / `neotales.ospm.core.` prefixes.

## Safety model (shared by every backend)

- **Structured argv only.** Builders return `neotales.exec.Command` values;
  operands are validated core types, never interpolated strings.
- **Query validation is Windows-specific.** Search queries reject leading
  `-` or `/`, `.`/`..`, over-long input, leading/trailing Unicode
  whitespace, C0/C1 controls, Unicode bidi/format characters, PowerShell
  smart quotes (U+2018..U+201B, U+201C..U+201D), and every
  batch-wrapper/PowerShell metacharacter
  (`& | < > ^ % ! " \` ; , ( ) $ ' { } * ?`) — mirroring and extending the
  Rust `validate_cli_query`. This matters because Scoop and Chocolatey
  resolve through `.cmd` batch shims on Windows, where metacharacters in an
  operand could be re-parsed by the command interpreter; winget is a native
  executable, but the same rule is applied uniformly.
- **Version and package-name validation.** `neotales.ospm.core` deliberately
  accepts some shapes Windows must refuse (Unix version ranges, scoped or
  `owner/repo` names, one internal `:`), so the checked builders and every
  execution helper validate again for Windows before anything runs:
  version pins reject `.cmd` metacharacters (`& | < > ^ % ! ( ) ; ,` …),
  a leading `/`, and drive-relative prefixes (`C:evil`); Scoop pins are
  stricter still (only `[A-Za-z0-9._-+]`). Package names reject
  drive-relative forms, any `:`/`@`, and (except Scoop's legitimate
  `bucket/app`) any `/`. Failures are `OspmError.InvalidVersion` /
  `InvalidPackageName`, raised before execution.

  The plain `install_command`/`upgrade_command`/`remove_command` builders
  keep their original infallible signatures for compatibility with the
  `neotales.ospm` facade (which delegates to them); use the fallible
  `checked_install_command` / `checked_upgrade_command` /
  `checked_remove_command` builders when constructing a command directly
  from an untrusted ref. The execution helpers (`install`, `upgrade`,
  `remove`) always run the checked validation first.
- **Sanitized errors.** Non-zero exits become
  `OspmError.command_failed(program, code, stderr)` (the constructor
  sanitizes program and detail); non-UTF-8 stdout fails with
  `OspmError.ParseError` (strict decoding, no lossy replacement).
- **Elevation is never wrapped.** winget and Chocolatey negotiate elevation
  themselves; Scoop is per-user. `allow_elevated` is accepted for uniform
  options but ignored by all three managers.
- **Timeouts are bounded by default.** `opts.timeout_ms: 0` means "use the
  backend default" (`DEFAULT_CLI_TIMEOUT_MS` = 300s for every CLI
  invocation, including `list`/`search` commands that take no options;
  `DEFAULT_INSTALLER_TIMEOUT_MS` = 900s for `WinInstaller`). A non-zero
  `timeout_ms` overrides the CLI default. Capture size is bounded by
  `neotales.exec`'s inherited stdlib cap (128 MiB per stream — larger than
  the Rust reference's 16 MiB; there is no per-command cap in the Blood
  exec builder yet).

## Examples

```blood
pub fn install_git() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("Git.Git", .Some("2.44.0"))?
    neotales.ospm.windows.Winget.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
// runs: winget install --exact --id Git.Git --silent
//       --accept-package-agreements --accept-source-agreements
//       --disable-interactivity --scope user --version 2.44.0

pub fn install_local_msi(path: str) -> () needs { std.sys.Process, std.sys.Env } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.windows.WinInstaller.install(.Msi, path)?
}
// builds and runs: <SystemRoot>\System32\msiexec.exe /i <path> /qn /norestart
```

## Backends and exact commands

Every backend exposes the same shape: `program()`, `is_available()`,
`install_command(pkg, opts)`, `remove_command(name, opts)`,
`list_command()`, `search_command(query)`, `update_command(opts)`, the
execution helpers `install` / `remove` / `list` / `search` / `update`, and
the pure parsers `parse_list_output(text)` / `parse_search_output(text)`.
All three also expose a per-package `upgrade_command(pkg, opts)` +
`upgrade(pkg, opts)` (plus the fallible `checked_*` builders noted above);
for those, `update_command` means something else (documented per backend
below).

| Backend | Program | Install | Remove | List | Search | Update | Version pin |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Winget` | `winget` | `winget install --exact --id <id> [--silent --accept-package-agreements --accept-source-agreements --disable-interactivity] [--scope user\|machine] [--version v]` | `winget uninstall --exact --id <id> [--disable-interactivity] --scope user` | `winget list --accept-source-agreements --disable-interactivity` | `winget search --accept-source-agreements --disable-interactivity -- q` | `winget source update` | `--version v` |
| `Chocolatey` | `choco` | `choco install [-y] [--force] [--version v] -- <name>` | `choco uninstall [-y] -- <name>` | `choco list -r` | `choco search -r -- q` | `choco upgrade all [-y]` (bulk) | `--version v` |
| `Scoop` | `scoop.cmd` on Windows, else `scoop` | `scoop install [--global] -- <name>[@ver]` | `scoop uninstall -- <name>` (user scope) | `scoop list` | `scoop search -- q` | `scoop update [--global]` (Scoop + all apps) | `name@ver` (install only) |

Notes per backend:

- **Winget non-interactive set.** With `non_interactive: true` (the default),
  install/upgrade add `--silent`, `--accept-package-agreements`,
  `--accept-source-agreements`, and `--disable-interactivity`; list/search
  always pass `--disable-interactivity` so they cannot prompt. Scope is
  `--scope machine` when `opts.global`, else `--scope user`.
  `RemoveOptions` has no scope field, so removal always passes
  `--scope user` — build machine-scope removals with a hand-made
  `neotales.exec.Command`.
- **Winget zero matches are not errors.** `winget list`/`search` exit with
  `0x8A150014` (`NO_APPLICATIONS_FOUND_HRESULT`; low byte `20` on
  non-Windows hosts) when nothing matches; `Winget.list()` /
  `Winget.search()` return `[]` for that code instead of failing.
- **Winget table parsing** derives *display-column* starts (terminal width:
  CJK/fullwidth scalars count 2, via `std.text.char_width`) from the dash
  separator row, measured on the raw line so indented tables align
  (falling back to the header's column starts when the separator is a
  single dash run, as winget prints), strips trailing CRs and then
  `\r` progress overwrites, drops a leading UTF-8 BOM, resets table state
  on blank lines, and treats a line followed by a separator as the next
  table's header rather than a row. It rejects rows that are not aligned
  under the columns (so a compact one-space table cannot silently
  mis-split). With ≥3 columns the first three are display name, ID, and
  version; the `Source` column — resolved from the header row (the column
  headed `Source`, with a positional fallback for localized headers) —
  becomes `InstalledPackage.source`, and for search the display name
  becomes the description when it differs from the ID.
- **Chocolatey** `-y` is added when `non_interactive`; `--force` maps
  `opts.force` on both install and per-package upgrade.
  `update_command` is the bulk `choco upgrade all` (Chocolatey has no
  source-refresh verb); per-package upgrades use
  `Chocolatey.upgrade_command(pkg, opts)`. `list -r` is the Chocolatey
  v2+ spelling (on v1, `choco list -r` without `--local-only` queries the
  remote feed, so v2+ is required). Pipe parsing reads `name|version`
  lines (split at the first `|`; a leading BOM is stripped) from
  `list -r` / `search -r` output.
- **Scoop** `--global` maps `opts.global` on install/upgrade/update.
  `RemoveOptions` has no scope field, so removal targets the user scope.
  `update_command` is `scoop update [--global]` (updates Scoop itself plus
  every installed app); `Scoop.upgrade_command(pkg, opts)` updates one app.
  A Scoop version pin positions an *install* (`name@ver`); `scoop update`
  cannot take one, so `Scoop.checked_upgrade_command` and `Scoop.upgrade`
  fail with `InvalidVersion` for a pinned ref instead of silently dropping
  the pin (the plain facade-compatible `upgrade_command` carries it as
  `name@ver`). The whitespace parser skips only exact `Name `/`Name\t`
  headers and `WARN:`/`WARN ` warnings (packages named `Namecheap-cli` or
  `WARNHlp` survive), strips a leading BOM, keeps versionless rows with an
  empty version, and reports the bucket column as the search description.

## WinInstaller: silent local installers

`WinInstaller` (`Msi`, `Msix`, `Nsis`, `InnoSetup`) plans and runs silent
local installer invocations, resolving `msiexec`/`powershell.exe` under
`%SystemRoot%\System32` (then `%WINDIR%`) when that root is plausible,
falling back to the bare program name (PATH lookup) otherwise — so a
writable PATH entry cannot shadow the real system binaries:

| Kind | Command |
| --- | --- |
| `Msi` | `<SystemRoot>\System32\msiexec.exe /i <path> /qn /norestart` |
| `Msix` | `<SystemRoot>\System32\WindowsPowerShell\v1.0\powershell.exe -NoProfile -NonInteractive -Command "Add-AppxPackage -Path ([System.Text.Encoding]::UTF8.GetString([System.Convert]::FromBase64String('<base64-path>'))) -ForceApplicationShutdown"` |
| `Nsis` | `<path> /S` |
| `InnoSetup` | `<path> /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-` |

- `WinInstaller.installer_command(kind, path)` (needs `std.sys.Env` for the
  SystemRoot lookup) and the pure `installer_command_with_root(kind, path,
  root)` are builders failing with `OspmError.InvalidPackageName` for
  unsafe paths; `WinInstaller.install(kind, path)` runs the result.
  Every installer command carries the 900s default timeout.
- Path validation is strict: non-empty, no leading `-`/`/` and no
  leading/trailing Unicode whitespace, no C0/C1 controls, no bidi/format
  characters, no PowerShell smart quotes (U+2018..U+201B,
  U+201C..U+201D), and none of `& | < > ^ % ! ( ) { } , " ; $ \`` or the
  wildcards `* ? [ ]` — so nothing reaching an installer program can be
  re-read as a switch or batch syntax. This is the one place a command
  string is composed (the PowerShell `-Command` argument), which is why
  the MSIX path is **Base64-encoded, never interpolated** (a verbatim
  `\\?\C:\` drive prefix is normalized first); an ASCII apostrophe is
  therefore allowed, e.g. `C:\Users\O'Brien\app.msix`.
  `WinInstaller.is_valid_path(path)` exposes the same check.
- `WinInstaller.from_extension(path)` detects `.msi` → `Msi` and
  `.msix`/`.msixbundle`/`.appx`/`.appxbundle` → `Msix` (case-insensitive).
  `.exe` is intentionally ambiguous (NSIS vs Inno Setup vs others) and
  returns `.None`; the caller must choose the kind explicitly — the same
  rule as the Rust `detect_kind_from_path`.
- Scope/target-directory/log-file options of the full Rust installer
  planner (portable extraction, `ALLUSERS`, `/DIR`, `/LOG`, Squirrel, WiX
  Burn, verified downloads, exit-code classification, uninstall planners),
  the native COM/WinRT winget backend (`winget.rs` in the Rust crate), and
  per-backend extras such as `is_installed`, custom executable overrides,
  and query/flag options are out of scope for this Blood port; the four
  standard silent shapes above are the contract.

## Develop

```sh
blood test lib/ospm/windows
blood check lib/ospm/windows
blood lint lib/ospm/windows
```

Tests cover every builder's exact argv (including winget's full
non-interactive flag set and the checked builders' rejection of
Windows-unsafe versions/names), the winget aligned-table parser (display
width, dynamic Source column, BOM/CRLF/double-CR, indented and
multi-table input, misaligned-row rejection) and `NO_APPLICATIONS_FOUND`
handling, search-query hardening, Chocolatey/Scoop parsers (BOM,
`Name*`/`WARN*` packages, empty-paren/versionless rows), `WinInstaller`
commands (System32 resolution, Base64 MSIX path) and path validation for
all four kinds, `is_available` on `MemFs` + `Env.Test`, and execution
helpers (install/upgrade/remove/list/search/update for every backend,
all four installer kinds) under `std.sys.Process.Test`.
