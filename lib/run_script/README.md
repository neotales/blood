# neotales.run_script (Blood)

Builds [`neotales.exec`](../exec) commands for 28 script runtimes through a
fluent builder API: argument passing without inserting arguments
into source, safe defaults, and per-runtime validation. A Blood
port of [`neotales-run-script`](https://github.com/neotales/rs-exec),
built on `neotales.exec.Command` (no shell evaluation anywhere). Depends
only on `neotales.exec`.

## Install

This package lives at `lib/run_script` in the `neotales/blood` workspace:

```blood
Package {
    name: "neotales.run_script"
    deps: [
        Dep { name: "neotales.exec" }
    ]
}
```

(That is the package's own manifest, shown in full — not a snippet
to copy.)

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/run_script`.

Builders are pure construction: they fail with `RunScriptError` and
need no services, except `build_temp`, which also needs
`{ std.sys.Fs, std.sys.Env }`. Running a built command is the `neotales.exec`
API (`Command.output()` / `run()` / `text()` need `std.sys.Process`
and fail with `neotales.exec.ExecError`), or the scoped
`run_temp_output()` / `run_temp_status()` terminals below, which
build, run, and always delete any temp script they created (they
need `{ std.sys.Fs, std.sys.Env, std.sys.Process }` and fail with
`RunScriptError`, wrapping execution failures as `RunScriptError.Exec`).

## The fluent builder

Every runtime has a companion type named for its program (`Bash`,
`Node`, `Deno`, `Pwsh`, `Cmd`, `Go`, ...) whose `new` / `file` /
`inline` / `script` constructors start a chain. Chain setters —
`.arg(a)` / `.args(xs)` for script arguments, `.shell_arg(a)` /
`.shell_args(xs)` for extra runtime flags (appended after the
runtime's default flags, before the script) — then finish with:

- `.build()` → `neotales.exec.Command`: for a file path or a direct-inline
  runtime. With no script set it is the bare `new_command`.
- `.build_temp()` → `(Option<TempScript>, neotales.exec.Command)`: like
  `build`, but inline source for a file-backed runtime is
  materialized to a private temp file (returned `.Some` — clean it
  up after running). A file path or a direct-inline runtime
  returns `.None`.
- `.run_temp_output()` → `neotales.exec.Output` and
  `.run_temp_status()` → `i32`: build (materializing a temp file
  when needed), run, and **always delete the temp file via
  `defer`** — on success and on failure alike, with no manual
  cleanup boilerplate. A non-zero exit is data (`Output` from
  `run_temp_output`, the code from `run_temp_status`); a failure
  to run at all fails `RunScriptError.Exec(neotales.exec.ExecError)`.

**Pass arguments safely to inline source.** The `_` sentinel is
`$0`, so the first caller argument is `$1` — arguments are never
spliced into the source text.

```blood
let bash = Bash.inline("printf '%s\\n' \"$1\"").arg("hello world").build()?
assert bash.get_args() == ["--noprofile", "--norc", "-eo", "pipefail", "-c", "printf '%s\\n' \"$1\"", "_", "hello world"]
assert bash.program() == "bash"
```

**Run a script file.** Per-runtime shapes apply (`python a.py x`,
`php -f a.php -- x`, `uv run a.py x`, `dotnet run --file Program.cs
-- a`, and so on):

```blood
let cmd = Node.file("app.mjs").args(["--port", "3000"]).build()?
assert cmd.get_args() == ["app.mjs", "--port", "3000"]
let py = Python.file("job.py").arg("--fast").build()?
let out = py.output()?   // exec: needs { std.sys.Process }, fails { neotales.exec.ExecError }
assert out.is_ok()
```

**Keep the safe defaults; opt in explicitly.** Deno gets no `-A`
and PowerShell no `-ExecutionPolicy Bypass` unless you ask with
`.allow_all()` / `.bypass()` (both idempotent):

```blood
assert Deno.file("app.ts").build()?.get_args() == ["run", "app.ts"]
assert Pwsh.file("a.ps1").build()?.get_args() == ["-NoLogo", "-NoProfile", "-File", "a.ps1"]
assert Deno.new().allow_all().file("app.ts").args(["--port", "8080"]).build()?.get_args() == ["run", "-A", "app.ts", "--port", "8080"]
assert Pwsh.new().bypass().file("deploy.ps1").args(["-Env", "staging"]).build()?.get_args() == ["-NoLogo", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "deploy.ps1", "-Env", "staging"]
assert PowerShell.new().bypass().file("a.ps1").build()?.get_args() == ["-NoLogo", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "a.ps1"]
```

**Use the generic builder directly.** `ScriptBuilder.new(runtime)`
takes any `Runtime`; `.script(input)` treats a single line ending
in a known extension as a path and everything else as inline
source (`is_script_path`):

```blood
assert Runtime.from_name("nushell") == .Some(.Nushell)
assert Runtime.from_name("/usr/bin/bash") == .None
assert Runtime.program(.Nushell) == "nu"
assert Runtime.extensions(.Python) == [".py", ".pyw"]
assert is_script_path(.Python, "app.py")
assert ScriptBuilder.new(.Python).script("print(1)").build()?.get_args() == ["-c", "print(1)"]
assert ScriptBuilder.new(.Bash).build()?.get_args() == []
assert new_command(.Bash).get_args() == []
```

**Run inline source on a file-backed runtime — leak-free.** Deno, Pwsh,
PowerShell, Fish, Nushell, Lua, Go, Dotnet, Php, Uv, Dart, Rscript,
and Tclsh (13 runtimes) have no direct inline flag, so the source
is materialized to a private temp file: a `0700` directory (mode
verified with `lstat` on POSIX hosts) containing a `0600` file,
under a validated temp base (see the security note below). Prefer
the scoped terminals, which create the temp file, run the command
through `neotales.exec`, and always delete it via `defer` — even
when execution fails. Execution options set on the builder
(`.cwd(...)`, `.env(...)`, `.stdin_text(...)`, `.timeout_ms(...)`)
apply to these runs too, and `run_temp_output_with` /
`run_temp_status_with` additionally take `neotales.exec.CommandDefaults`:

```blood
test "scoped temp run cleans up" {
    provide { std.sys.MemFs, std.sys.Env.Test, std.sys.Process.Test } {
        let out = Deno.inline("console.log(Deno.args)").args(["a"]).run_temp_output()?
        assert out.is_ok()
        assert Deno.inline("console.log(1)").run_temp_status()? == 0
        // No blood-run-script-* temp directory remains under the temp base.
    }
}
```

The manual form still works: `build_temp` materializes the source to
a private temp file; run the command, then `cleanup()` — or register
`defer TempScript.remove_quiet(move ts)` right after `build_temp`
to get the same always-delete guarantee (including when validation
of the materialized file fails inside `build_temp` itself):

```blood
test "temp deno" {
    provide { std.sys.MemFs, std.sys.Env.Test } {
        let (ts_opt, cmd) = Deno.new().allow_all().inline("console.log(Deno.args)").args(["a", "b"]).build_temp()?
        match ts_opt {
            .Some(ts) => {
                assert cmd.get_args() == ["run", "-A", ts.path(), "a", "b"]
                assert ts.path().ends_with(".ts")
                ts.cleanup()?
            }
            .None => assert false,
        }
    }
}
```

On a host, provide `std.sys.Host` instead of the test layers.
`cleanup()` needs `{ std.sys.Fs }`; `TempScript.remove_quiet(ts)`
is the failure-swallowing variant for `defer`;
`TempScript.command(args)`
rebuilds the command for the same file *preserving* the
originating builder's shell flags (`allow_all`/`bypass`/custom
`shell_arg`s) and exec options (`cwd`/`env`/`stdin`/`timeout`/stdio
modes) — it does not drop them. `TempScript.create_with_random`
additionally needs `{ std.sys.Random }` and fails closed if OS
entropy is unavailable, instead of degrading to a predictable
nonce. Php source without a `<?`
opener gets `<?php` prepended automatically; PowerShell 5.1 temp
files get a UTF-8 BOM on Windows targets. Building plain
`.build()` on a file-backed runtime with inline source fails
`UnsupportedOperation` — use `build_temp`.

**Temp base trust.** The base directory is the first *trusted*
of `TMPDIR`/`TEMP`/`TMP` (absolute, no NUL, no `..` segment;
anything else is passed over), else `C:\Windows\Temp` or `/tmp`.
Before and after ensuring it exists, every ancestor is checked
with `lstat`: symlinked ancestors are refused, as are
group/world-writable directories without the sticky bit (the
`/tmp` model passes). Directory ownership is not checked —
`std.sys.Stat` exposes no uid, so the mode/symlink checks are the
enforceable subset; do not point `TMPDIR` at a directory you do
not control. A failed creation (verification or write) removes
the half-made directory, so failures never leak temp dirs.

**Invalid combinations fail typed, without echoing your script.**
Go rejects a first script argument ending in `.go` (it would be
read as a second source file), and Cmd rejects script arguments:

```blood
let bad = try Go.file("main.go").arg("other.go").build()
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
  `neotales.exec.which`), so construction is deterministic on Linux, macOS,
  and Windows. One divergence from the Rust reference registry:
  on Windows it names six executables `RUN_WIN_{BASH,BUN,DOTNET,GO,PWSH,SH}_EXE`;
  `env_override_key` here returns the POSIX-style names on every
  platform, since builders never consult the overrides.
- **Core builder** (`builder.blood`): `ScriptBuilder.new(runtime)`,
  setters `.file(path)` / `.inline(source)` / `.script(input)`
  (file-vs-inline auto-detection), `.arg(a)` / `.args(xs)`,
  `.shell_arg(a)` / `.shell_args(xs)` (appended after the default
  flags), `.allow_all()` (Deno `-A`) and `.bypass()`
  (`-ExecutionPolicy Bypass`; replaces any existing
  case-insensitive `-ExecutionPolicy <value>` pair instead of
  stacking a second flag); exec options `.cwd(dir)`, `.env(k, v)` /
  `.envs(pairs)` / `.env_remove(k)` / `.env_clear()`,
  `.stdin_text(s)` / `.stdin_bytes(b)`, `.timeout_ms(ms)`,
  `.stdout(mode)` / `.stderr(mode)` (applied to every built
  command); terminals `.build()`,
  `.build_temp()`, and the scoped `.run_temp_output()` /
  `.run_temp_status()` (build + run + always delete the temp file
  via `defer`; execution failures wrap as `RunScriptError.Exec`),
  plus `.run_temp_output_with(defaults)` /
  `.run_temp_status_with(defaults)` taking
  `neotales.exec.CommandDefaults` for unset timeout/stdio settings.
  Plus the public helpers `new_command(r)` (bare
  program) and `is_script_path(r, input)`. Direct-inline shapes:
  POSIX shells `-c <source> _ <args>`, Python `-c`, Node/Bun/
  Elixir/Groovy/Julia/Perl/Racket/Ruby `-e <source> -- <args>`,
  Awk `-- <script> <operands>`, Cmd `/d /c <source>`.
- **Per-runtime companions** (`adapters.blood`): a named type per
  runtime (`Bash`, `Node`, `Cmd`, `Go`, `Nu`/`Nushell`, …) with
  `new()` / `file(path)` / `inline(source)` / `script(input)`
  starting a `ScriptBuilder` — uniformly, with no per-runtime
  wrapper types. `.allow_all()` / `.bypass()` and every other
  `ScriptBuilder` setter chain directly off any companion
  constructor, so `Deno.new().allow_all().file("app.ts")`,
  `Deno.file("app.ts").allow_all()`, and
  `Pwsh.new().bypass().file("a.ps1")` all work the same way.
- **`TempScript`**: `create(r, source)`,
  `create_with_random(r, source)` (128-bit OS-entropy nonce,
  fails closed), `path()`, `command(args)` (preserving the
  originating builder's shell flags and exec options),
  `cleanup()`, and `remove_quiet(ts)` (ignores every failure; the
  `defer` companion to `create`/`build_temp`).

Validation highlights: Dotnet routes by extension (`.cs`/`.csx` →
`run --file`, `.dll`/`.exe` → direct, else `run --project`); Go
requires a local `.go` file (case-sensitive extension, filename
does not start with `-`, no `://`, no Windows UNC/device prefix)
and rejects a first `.go` argument (checked before inline source
is written to a temp file); Cmd file requires `.bat`/`.cmd` and path
characters `A-Za-z0-9_-.\/:`, and Cmd inline rejects
multi-line/empty source and any arguments. A relative script path
starting with `-` is normalized to `./-...` so it cannot be
mistaken for an interpreter option. A Deno `.allow_all()` (or a
shell flag `-A`) grants all permissions — that is not a sandbox;
the temp file is merely private.

## Errors

`RunScriptError`: `InvalidArgument`, `UnsupportedOperation`,
`IoError`, `InvalidPath`, and `Exec(neotales.exec.ExecError)`.
`describe()` reports only the failure kind/message — never script
text or captured output.

## Develop

```sh
blood test lib/run_script
blood check lib/run_script
blood lint lib/run_script
```

## Licence

MIT (see repository `LICENSE.md`).
