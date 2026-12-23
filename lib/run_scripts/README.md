# run_scripts (Blood)

Builds [`exec`](../exec) commands for 28 script runtimes: argument
passing without inserting arguments into source, safe defaults, and
per-runtime validation. A Blood port of
[`neotales-run-script`](https://github.com/neotales/rs-exec), built on
`exec.Command` (no shell evaluation anywhere). Depends only on
`exec`.

## Install

This package lives at `lib/run_scripts` in the `neotales/blood` workspace:

```blood
Package { name: "run_scripts" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/run_scripts`.

Builders are pure construction: they fail with `RunScriptError` and
need no services, except the temp-backed forms, which also need
`{ std.sys.Fs, std.sys.Env }`. Running a built command is the `exec`
API (`Command.output()` / `run()` / `text()` need `std.sys.Process`
and fail with `exec.ExecError`).

## Examples

**Pass arguments safely to inline source.** The `_` sentinel is
`$0`, so the first caller argument is `$1` — arguments are never
spliced into the source text.

```blood
let bash = bash_inline("printf '%s\\n' \"$1\"", ["hello world"])?
assert bash.get_args() == ["--noprofile", "--norc", "-eo", "pipefail", "-c", "printf '%s\\n' \"$1\"", "_", "hello world"]
assert bash.program() == "bash"
```

**Run a script file.** Per-runtime adapters apply that runtime's
file shape (`python a.py x`, `php -f a.php -- x`, `uv run a.py x`,
`dotnet run --file Program.cs -- a`, and so on):

```blood
let cmd = python_file("job.py", ["--fast"])?
let out = cmd.output()?   // exec: needs { std.sys.Process }, fails { exec.ExecError }
assert out.is_ok()
```

**Keep the safe defaults; opt in explicitly.** Deno gets no `-A`
and PowerShell no `-ExecutionPolicy Bypass` unless you ask:

```blood
assert deno_file("app.ts", [])?.get_args() == ["run", "app.ts"]
assert pwsh_file("a.ps1", [])?.get_args() == ["-NoLogo", "-NoProfile", "-File", "a.ps1"]
assert deno_file_allow_all("app.ts", [])?.get_args() == ["run", "-A", "app.ts"]
assert pwsh_file_bypass("a.ps1", [])?.get_args()[3] == "Bypass"
```

**Resolve a runtime by name, then dispatch file vs inline.**
`script_command` treats a single line ending in a known extension
as a path and everything else as inline source:

```blood
assert Runtime.from_name("nushell") == .Some(.Nushell)
assert Runtime.from_name("/usr/bin/bash") == .None
assert Runtime.program(.Nushell) == "nu"
assert Runtime.extensions(.Python) == [".py", ".pyw"]
assert is_script_path(.Python, "app.py")
assert python_script("print(1)", [])?.get_args() == ["-c", "print(1)"]
```

**Run inline source on a file-backed runtime.** Deno, Pwsh, Fish,
Nushell, Lua, Go, Dotnet, Php, Uv, Dart, Rscript, and Tclsh have no
direct inline flag, so `deno_inline` and friends materialize the
source to a private temp file; run the command, then `cleanup()`:

```blood
test "temp deno" {
    provide { std.sys.MemFs, std.sys.Env.Test } {
        let (ts, cmd) = deno_inline("console.log(1)", ["a"])?
        assert cmd.get_args() == ["run", ts.path(), "a"]
        assert ts.path().ends_with(".ts")
        ts.cleanup()?
    }
}
```

On a host, provide `std.sys.Host` instead of the test layers.
`cleanup()` needs `{ std.sys.Fs }`; `TempScript.command(args)`
rebuilds the command for the same file. Php source without a
`<?` opener gets `<?php` prepended automatically.

**Replace the shell-argument prefix wholesale.** Passing
`shell_args` swaps the default flags (Bash `--noprofile --norc
-eo pipefail`, Sh `-e`, Deno `run`, …) for exactly yours:

```blood
let bare = file_with_shell_args(.Bash, "a.sh", [], ["y"])?
assert bare.get_args() == ["a.sh", "y"]
let traced = inline_with_shell_args(.Sh, "echo hi", ["-x"], ["a"])?
assert traced.get_args() == ["-x", "-c", "echo hi", "_", "a"]
```

**Invalid combinations fail typed, without echoing your script.**
Go rejects a first script argument ending in `.go` (it would be
read as a second source file), and Cmd rejects script arguments:

```blood
let bad = try go_file("main.go", ["other.go"])
assert bad.is_err()
assert RunScriptError.InvalidArgument { message: "bad combo" }.describe() == "invalid argument: bad combo"
```

## API overview

- **Catalog** (`runtime.blood`): `Runtime` covers the 28 reference
  runtimes — `Awk`, `Bash`, `Brush`, `Bun`, `Cmd`, `Dart`, `Deno`,
  `Dotnet`, `Elixir`, `Fish`, `Go`, `Groovy`, `Julia`, `Lua`,
  `Node`, `Nushell`, `Perl`, `Php`, `PowerShell`, `Pwsh`, `Python`,
  `Racket`, `Ruby`, `Rscript`, `Sh`, `Tclsh`, `Uv`, `Zsh`. Helpers:
  `from_name` (name/alias, exact match → runtime), `program` (bare
  executable name), `extensions` (script-path extensions),
  `env_override_key` (`RUN_BASH_EXE`, `RUN_NODE_EXE`, `COMSPEC` for
  Cmd, `POWERSHELL_EXE`, …). Builders emit the bare program name
  and leave lookup to spawn (or resolve it yourself via
  `exec.which`), so construction is deterministic on Linux, macOS,
  and Windows.
- **Core builders** (`builder.blood`):
  - `new_command(r)` — bare program, no script flags.
  - `file_command(r, path, args)` /
    `file_with_shell_args(r, path, shell_args, args)`.
  - `inline_command(r, source, args)` /
    `inline_with_shell_args(...)` — direct-flag runtimes only
    (POSIX shells `-c <source> _ <args>`, Python `-c`,
    Node/Bun/Elixir/Groovy/Julia/Perl/Racket/Ruby `-e <source> --
    <args>`, Awk `-- <script> <operands>`, Cmd `/d /c <source>`).
    File-backed runtimes fail `UnsupportedOperation` here — use
    the temp forms.
  - `inline_temp(r, source, args)` /
    `inline_temp_with_shell_args(...)` → `(TempScript, exec.Command)`.
  - `is_script_path(r, input)` — single line ending in a known
    extension (after trimming).
  - `script_command(r, input, args)` — file when `is_script_path`,
    else inline; `script_temp` / `script_temp_with_shell_args`
    return `(Option<TempScript>, exec.Command)` (`.None` for a file).
- **Adapters** (`adapters.blood`): the named per-runtime helpers
  (`bash_file` / `bash_inline` / `bash_script`, `deno_file`,
  `nu_file`, `go_file`, …), including the opt-ins `*_allow_all`
  (Deno) and `*_bypass` (Pwsh/PowerShell).
- **`TempScript`**: `create(r, source)`, `path()`, `command(args)`,
  `cleanup()`.

Validation highlights: Dotnet routes by extension (`.cs`/`.csx` →
`run --file`, `.dll`/`.exe` → direct, else `run --project`); Go
requires a local `.go` file (no leading `-`, no `://`); Cmd file
requires `.bat`/`.cmd` and path characters `A-Za-z0-9_-.\/:`, and
Cmd inline rejects multi-line/empty source and any arguments. A
relative script path starting with `-` is normalized to `./-...`
so it cannot be mistaken for an interpreter option. A Deno
`*_allow_all` or a `shell_args` containing `-A` grants all
permissions — that is not a sandbox; the temp file is merely
private.

## Errors

`RunScriptError`: `InvalidArgument`, `UnsupportedOperation`,
`IoError`, `InvalidPath`, and `Exec(exec.ExecError)`.
`describe()` reports only the failure kind/message — never script
text or captured output.

## Develop

```sh
blood test lib/run_scripts
blood check lib/run_scripts
blood lint lib/run_scripts
```

## Licence

MIT (see repository `LICENSE.md`).
