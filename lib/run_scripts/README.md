# run_scripts (Blood)

Builds [`exec`](../exec) commands for 28 script runtimes: argument
passing without inserting arguments into source, safe defaults, and
per-runtime validation. A Blood port of
[`neotales-run-script`](https://github.com/neotales/rs-exec), built on
`exec.Command` (no shell evaluation anywhere). Depends only on
`exec`.

```blood
namespace run_scripts

// Inline source: the `_` sentinel makes the first argument `$1`.
let bash = bash_inline("printf '%s\\n' \"$1\"", ["hello world"])?
assert bash.get_args() == ["--noprofile", "--norc", "-eo", "pipefail", "-c", "printf '%s\\n' \"$1\"", "_", "hello world"]

// Safe defaults: Deno gets no `-A`, PowerShell no `-ExecutionPolicy Bypass`.
assert deno_file("app.ts", [])?.get_args() == ["run", "app.ts"]
assert pwsh_file("a.ps1", [])?.get_args() == ["-NoLogo", "-NoProfile", "-File", "a.ps1"]

// Opt in explicitly:
assert deno_file_allow_all("app.ts", [])?.get_args() == ["run", "-A", "app.ts"]
assert pwsh_file_bypass("a.ps1", [])?.get_args()[3] == "Bypass"

// `script` treats a single line ending in a known extension as a path.
assert is_script_path(.Python, "app.py")
assert python_script("print(1)", [])?.get_args() == ["-c", "print(1)"]
```

## Runtimes and shapes

`Runtime` covers the 28 reference runtimes: `Awk`, `Bash`, `Brush`,
`Bun`, `Cmd`, `Dart`, `Deno`, `Dotnet`, `Elixir`, `Fish`, `Go`,
`Groovy`, `Julia`, `Lua`, `Node`, `Nushell` (`nu`), `Perl`, `Php`,
`PowerShell`, `Pwsh`, `Python`, `Racket`, `Ruby`, `Rscript`, `Sh`,
`Tclsh`, `Uv`, `Zsh`. Catalog helpers: `from_name` (name/alias →
runtime), `program` (bare executable name), `extensions` (script-path
extensions), `env_override_key` (`RUN_BASH_EXE`, `RUN_NODE_EXE`,
`COMSPEC` for `cmd`, `POWERSHELL_EXE`, ... — documented for
resolving the executable yourself via `exec.which`; builders emit
the bare name and leave lookup to spawn, so construction is
deterministic on Linux, macOS, and Windows).

Core builders (in `builder.blood`):

- `new_command(r)` — bare program, no script flags.
- `file_command(r, path, args)` / `file_with_shell_args(r, path,
  shell_args, args)` — `shell_args` replace the default prefix
  (Bash `--noprofile --norc -eo pipefail`, Sh `-e`, Zsh
  `--no-rcs -e -o pipefail`, Brush, Deno `run`, PowerShell
  `-NoLogo -NoProfile -File`, Cmd `/d /c`). Dotnet routes by
  extension (`.cs`/`.csx` → `run --file`, `.dll`/`.exe` → direct,
  else `run --project`); Awk/Php use `-f <path> -- <args>`;
  Uv/Dart use `run <path> <args>`.
- `inline_command(r, source, args)` /
  `inline_with_shell_args(...)` — direct-flag runtimes only:
  POSIX shells `-c <source> _ <args>` (the `_` is `$0`, so `$1` is
  the first caller argument), Python `-c`, Node/Bun/Elixir/
  Groovy/Julia/Perl/Racket/Ruby `-e <source> -- <args>`, Awk
  `-- <script> <operands>`, Cmd `/d /c <source>`.
- `inline_temp(r, source, args)` /
  `inline_temp_with_shell_args(...)` — for file-backed runtimes
  (Deno, Pwsh/PowerShell, Fish, Nushell, Lua, Go, Dotnet, Php,
  Uv, Dart, Rscript, Tclsh): materializes source to a private
  temp file and returns `(TempScript, exec.Command)`. Run the
  command, then `cleanup()`. Php source without `<?` gets
  `<?php` prepended.
- `is_script_path(r, input)` — single line ending in a known
  extension (after trimming).
- `script_command(r, input, args)` — file when `is_script_path`,
  else `inline_command`; `script_temp`/`script_temp_with_shell_args`
  return `(Option<TempScript>, exec.Command)` for the temp-backed
  inline branch (`.None` for a file).

`adapters.blood` provides the named per-runtime helpers
(`bash_file`/`bash_inline`/`bash_script`, `deno_file`, `nu_file`,
`go_file`, ...), including the opt-ins `*_allow_all` (Deno) and
`*_bypass` (Pwsh/PowerShell).

## Validation and defaults

- **Deno** runs `run` without `-A` by default; only `*_allow_all`
  or `shell_args` containing `-A` grant all permissions (not a
  sandbox — the temp file is merely private).
- **Pwsh/PowerShell** run `-NoLogo -NoProfile -File <path>`
  without `-ExecutionPolicy Bypass`; only `*_bypass` opts in.
  Arguments after the path follow PowerShell parameter binding.
- **Cmd**: inline rejects multi-line/empty source and any script
  arguments; file requires a `.bat`/`.cmd` extension and a
  restricted path character set (`A-Za-z0-9_-.\/:`), no arguments.
- **Go**: the path must be a local `.go` file (filename not
  starting with `-`, no `://`), and a first script argument
  ending in `.go` is rejected (`go run` would treat it as a
  source file).
- A relative script path starting with `-` is normalized to
  `./-...` so it cannot be mistaken for an interpreter option.

## Errors

`RunScriptError`: `InvalidArgument`, `UnsupportedOperation`,
`IoError`, `InvalidPath`, and `Exec(exec.ExecError)`. `describe()`
reports only the failure kind/message — never script text or
captured output.

## Develop

```sh
blood test lib/run_scripts
blood check lib/run_scripts
blood lint lib/run_scripts
```
