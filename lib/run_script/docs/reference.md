# neotales.run_script reference

Namespace: `neotales.run_script`. Depends on `neotales.exec` (capabilities `.Clock`, `.Env`, `.Fs`, `.Process`, `.Scheduler`, `.Stdio`). Building a command returns `neotales.exec.Command`; running it needs the usual `std.sys.Process` wiring through `neotales.exec`.

## Runtime enum

Variants: `Awk`, `Bash`, `Brush`, `Bun`, `Cmd`, `Dart`, `Deno`, `Dotnet`, `Elixir`, `Fish`, `Go`, `Groovy`, `Julia`, `Lua`, `Node`, `Nushell`, `Perl`, `Php`, `PowerShell`, `Pwsh`, `Python`, `Racket`, `Ruby`, `Rscript`, `Sh`, `Tclsh`, `Uv`, `Zsh`.

Methods: `Runtime.program(r) -> str` (for example `.Nushell` -> `"nu"`, `.Rscript` -> `"Rscript"`), `Runtime.from_name(name) -> Option<Runtime>` (`nu` and `nushell` both name Nushell; matching is exact), `Runtime.extensions(r) -> Vec<str>`, `Runtime.env_override_key(r) -> str` (for example `.Cmd` -> `"COMSPEC"`, `.PowerShell` -> `"POWERSHELL_EXE"`, most others -> `"RUN_<NAME>_EXE"`).

Helper: `is_script_path(runtime, input) -> bool`, free `new_command(runtime) -> neotales.exec.Command` (bare program, no script flags).

## Adapters

One struct per runtime (`Awk`, `Bash`, `Brush`, `Bun`, `Cmd`, `Dart`, `Deno`, `Dotnet`, `Elixir`, `Fish`, `Go`, `Groovy`, `Julia`, `Lua`, `Node`, `Nu`, `Nushell`, `Perl`, `Php`, `PowerShell`, `Pwsh`, `Python`, `Racket`, `Ruby`, `Rscript`, `Sh`, `Tclsh`, `Uv`, `Zsh`), each with `new()`, `file(path)`, `inline(source)`, and `script(input)` returning a `ScriptBuilder`. `Nu` and `Nushell` are the same runtime; `Pwsh` and `PowerShell` are the same runtime.

## ScriptBuilder

Constructors: `ScriptBuilder.new(runtime)`.

Source selection (latest wins): `file(path)`, `inline(source)`, `script(input)`.

Arguments: `arg(a)`, `args(xs)`, `shell_arg(a)`, `shell_args(xs)` (after default flags, before the script).

Permission opt-ins: `allow_all()` (Deno `-A`; no-op if `-A` or `--allow-all` already present), `bypass()` (PowerShell execution policy).

Execution options: `cwd(dir)`, `env(key, value)`, `envs(pairs)`, `env_remove(key)`, `env_clear()`, `stdin_text(s)`, `stdin_bytes(bytes)`, `timeout_ms(ms)`, `stdout(mode)`, `stderr(mode)`.

Finishes: `build() -> Command fails { RunScriptError }`, `build_temp() -> (Option<TempScript>, Command)` (needs `std.sys.Fs`, `std.sys.Env`), `run_temp_output()`, `run_temp_output_with(defaults)`, `run_temp_status()`, `run_temp_status_with(defaults)` (need `std.sys.Fs`, `std.sys.Env`, `std.sys.Process`; delete any temp file they created, including on failure).

Example flag shapes (verified in tests): `Bash.file("a.sh")` -> `["--noprofile", "--norc", "-eo", "pipefail", "a.sh"]` with a leading-dash path guarded as `"${dash_prefix}-x.sh"`; `Sh.file("a.sh")` -> `["-e", "a.sh"]`; `Python.inline("print(1)").arg("a")` -> `["-c", "print(1)", "a"]`; `Deno.file("app.ts")` -> `["run", "app.ts"]`, with `allow_all()` -> `["run", "-A", "app.ts"]`; `Go.file("main.go")` -> `["run", "main.go"]`; `Dotnet.file("Program.cs")` -> `["run", "--file", "Program.cs", "--", "a"]` with an argument; `Uv.file("a.py")` -> `["run", "a.py", "x"]`. Check `blood map --sig lib/run_script` for the full surface before relying on a specific flag shape.

## TempScript

`TempScript.create(runtime, source)`, `TempScript.create_with_random(runtime, source)`, `path()`, `command(args) fails { RunScriptError }`, `cleanup()`, `remove_quiet()`.

## Errors

`RunScriptError` enum with `RunScriptError.describe(err)`. Build-time failures include unsupported inline execution for file-backed runtimes and invalid `Cmd` inline input (newlines, arguments, or empty source).

## Not supported

- Shell interpolation of script arguments into source. Arguments are argv.
- Implicit permission grants. Use `allow_all()` and `bypass()` explicitly.
- Running a runtime whose program is not installed. Resolve with `neotales.exec.which` first if the child environment is cleared.
