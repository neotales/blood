# neotales.ospm.windows (Blood)

Windows package-manager CLI backends — `winget`, Chocolatey (`choco`), and
Scoop — plus silent local-installer orchestration for MSI, MSIX/AppX, NSIS,
and Inno Setup. Built on the validated types in `neotales.ospm.core` and
structured process execution in `neotales.exec`. A Blood port of the CLI
backends and installer planning in
[`rs-ospm`'s windows crate](https://github.com/neotales/rs-ospm/tree/dev/windows).
No shell is ever invoked by this package (see the Scoop/Chocolatey shim note
under Safety).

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
  `-` or `/` and every batch-wrapper/PowerShell metacharacter
  (`& | < > ^ % ! " \` ; , ( ) $ ' { } * ?`) plus controls — mirroring the
  Rust `validate_cli_query`. This matters because Scoop and Chocolatey
  resolve through `.cmd` batch shims on Windows, where metacharacters in an
  operand could be re-parsed by the command interpreter; winget is a native
  executable, but the same rule is applied uniformly.
- **Sanitized errors.** Non-zero exits become
  `OspmError.command_failed(program, code, sanitize_stderr_default(stderr))`.
- **Elevation is never wrapped.** winget and Chocolatey negotiate elevation
  themselves; Scoop is per-user. `allow_elevated` is accepted for uniform
  options but ignored by all three managers.
- **Timeouts** from a non-zero `opts.timeout_ms` are applied to the command.

## Examples

```blood
pub fn install_git() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("Git.Git", .Some("2.44.0"))?
    neotales.ospm.windows.Winget.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
// runs: winget install --exact --id Git.Git --silent
//       --accept-package-agreements --accept-source-agreements
//       --disable-interactivity --scope user --version 2.44.0

pub fn install_local_msi(path: str) -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.windows.WinInstaller.install(.Msi, path)?
}
// builds and runs: msiexec /i <path> /qn /norestart
```

## Backends and exact commands

Every backend exposes the same shape: `program()`, `is_available()`,
`install_command(pkg, opts)`, `remove_command(name, opts)`,
`list_command()`, `search_command(query)`, `update_command(opts)`, the
execution helpers `install` / `remove` / `list` / `search` / `update`, and
the pure parsers `parse_list_output(text)` / `parse_search_output(text)`.
`Winget` and `Chocolatey` also expose a per-package `upgrade_command(pkg,
opts)` + `upgrade(pkg, opts)`; for those, `update_command` means something
else (documented per backend below).

| Backend | Program | Install | Remove | List | Search | Update | Version pin |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Winget` | `winget` | `winget install --exact --id <id> [--silent --accept-package-agreements --accept-source-agreements --disable-interactivity] [--scope user\|machine] [--version v]` | `winget uninstall --exact --id <id> [--disable-interactivity] --scope user` | `winget list --accept-source-agreements` | `winget search --accept-source-agreements -- q` | `winget source update` | `--version v` |
| `Chocolatey` | `choco` | `choco install [-y] [--force] [--version v] -- <name>` | `choco uninstall [-y] -- <name>` | `choco list -r` | `choco search -r -- q` | `choco upgrade all [-y]` (bulk) | `--version v` |
| `Scoop` | `scoop` | `scoop install [--global] -- <name>[@ver]` | `scoop uninstall -- <name>` (user scope) | `scoop list` | `scoop search -- q` | `scoop update` (Scoop + all apps) | `name@ver` |

Notes per backend:

- **Winget non-interactive set.** With `non_interactive: true` (the default),
  install/upgrade add `--silent`, `--accept-package-agreements`,
  `--accept-source-agreements`, and `--disable-interactivity`. Scope is
  `--scope machine` when `opts.global`, else `--scope user`.
  `RemoveOptions` has no scope field, so removal always passes
  `--scope user` — build machine-scope removals with a hand-made
  `neotales.exec.Command`.
- **Winget table parsing** derives column starts from the dash separator
  row (falling back to the header's column starts when the separator is a
  single dash run, as winget prints), slices cells by character column,
  strips `\r` progress overwrites, and rejects rows that are not aligned
  under the columns (so a compact one-space table cannot silently
  mis-split). With ≥3 columns the first three are display name, ID, and
  version; the `Source` column (when present) becomes
  `InstalledPackage.source`, and for search the display name becomes the
  description when it differs from the ID.
- **Chocolatey** `-y` is added when `non_interactive`; `--force` maps
  `opts.force`. `update_command` is the bulk `choco upgrade all` (Chocolatey
  has no source-refresh verb); per-package upgrades use
  `Chocolatey.upgrade_command(pkg, opts)`. Pipe parsing reads `name|version`
  lines from `list -r` / `search -r` output.
- **Scoop** `--global` maps `opts.global` on install/upgrade/update.
  `RemoveOptions` has no scope field, so removal targets the user scope.
  `update_command` is bare `scoop update` (updates Scoop itself plus every
  installed app); `Scoop.upgrade_command(pkg, opts)` updates one app.
  Search reports the bucket column as the entry description.

## WinInstaller: silent local installers

`WinInstaller` (`Msi`, `Msix`, `Nsis`, `InnoSetup`) plans and runs silent
local installer invocations:

| Kind | Command |
| --- | --- |
| `Msi` | `msiexec /i <path> /qn /norestart` |
| `Msix` | `powershell.exe -NoProfile -NonInteractive -Command "Add-AppxPackage -Path '<path>' -ForceApplicationShutdown"` |
| `Nsis` | `<path> /S` |
| `InnoSetup` | `<path> /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-` |

- `WinInstaller.installer_command(kind, path)` is a pure builder failing
  with `OspmError.InvalidPackageName` for unsafe paths;
  `WinInstaller.install(kind, path)` runs it. This is the one place a
  command string is composed (the PowerShell `-Command` argument), which is
  why path validation is strict: non-empty, no controls, and none of
  `"`, `'`, `;`, `$`, backtick, or `* ? [ ]` — so the single-quoted MSIX
  path literal cannot break out, and no batch-wrapper metacharacters reach
  the NSIS/Inno executables. `WinInstaller.is_valid_path(path)` exposes the
  same check.
- `WinInstaller.from_extension(path)` detects `.msi` → `Msi` and
  `.msix`/`.msixbundle`/`.appx`/`.appxbundle` → `Msix` (case-insensitive).
  `.exe` is intentionally ambiguous (NSIS vs Inno Setup vs others) and
  returns `.None`; the caller must choose the kind explicitly — the same
  rule as the Rust `detect_kind_from_path`.
- Scope/target-directory/log-file options of the full Rust installer
  planner (portable extraction, `ALLUSERS`, `/DIR`, `/LOG`, Squirrel, WiX
  Burn, verified downloads) are out of scope for this Blood port; the four
  standard silent shapes above are the contract.

## Develop

```sh
blood test lib/ospm/windows
blood check lib/ospm/windows
blood lint lib/ospm/windows
```

Tests cover every builder's exact argv (including winget's full
non-interactive flag set), the winget aligned-table parser plus its
misaligned-row rejection, Chocolatey/Scoop parsers, `WinInstaller` commands
and path validation for all four kinds, `is_available` on `MemFs` +
`Env.Test`, and execution helpers under `std.sys.Process.Test`.
