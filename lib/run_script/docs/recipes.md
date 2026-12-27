# neotales.run_script recipes

## Pick a runtime three ways

Adapters exist for `Awk`, `Bash`, `Brush`, `Bun`, `Cmd`, `Dart`, `Deno`, `Dotnet`, `Elixir`, `Fish`, `Go`, `Groovy`, `Julia`, `Lua`, `Node`, `Nu`, `Nushell`, `Perl`, `Php`, `PowerShell`, `Pwsh`, `Python`, `Racket`, `Ruby`, `Rscript`, `Sh`, `Tclsh`, `Uv`, and `Zsh` (28 runtimes; `Nu` and `Nushell` name the same runtime, as do `Pwsh` and `PowerShell`). Each adapter has `file(path)`, `inline(source)`, `script(input)`, and `new()` constructors returning a `ScriptBuilder`. `ScriptBuilder.new(runtime)` and `new_command(runtime)` are the generic forms.

```blood
let py = neotales.run_script.Python.file("app.py").arg("x").build()?
assert py.get_args() == ["app.py", "x"]
let sh = neotales.run_script.Sh.file("a.sh").build()?
assert sh.get_args() == ["-e", "a.sh"]
let bash = neotales.run_script.Bash.inline("printf '%s' \"$1\"").arg("hello world").build()?
assert bash.get_args().len() > 0u64
```

`script(input)` dispatches: if `is_script_path(runtime, input)` names it a script path for that runtime, it is treated as a file; otherwise as inline source. The latest of `file`, `inline`, and `script` wins.

## Pass script arguments as argv

```blood
let cmd = neotales.run_script.Node.inline("console.log(process.argv)").arg("a b").build()?
assert cmd.get_args() == ["-e", "console.log(process.argv)", "--", "a b"]
```

`arg` appends one script argument, `args` appends a list. Values with spaces stay one argv element. Extra runtime flags go through `shell_arg` and `shell_args`, placed after the runtime default flags and before the script.

## Opt in to permissions

```blood
assert neotales.run_script.Deno.file("app.ts").allow_all().build()?.get_args() == ["run", "-A", "app.ts"]
assert neotales.run_script.Pwsh.file("a.ps1").bypass().build()?.get_args() == ["-NoLogo", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "a.ps1"]
```

`allow_all()` adds `-A` for Deno (idempotent, and a no-op if `-A` or `--allow-all` is already a shell flag). On other runtimes it merely adds the flag. `bypass()` adds the PowerShell execution-policy bypass spelling. Defaults are safe: neither flag is added unless requested.

## File-backed runtimes: `build` versus temp files

Some runtimes run inline source directly (`Bash` gets `-c` with a `_` dollar-zero sentinel, `Python` gets `-c`, `Node` gets `-e ... --`). Others need a file. For those, plain `build()` on inline source fails with an unsupported-operation style `RunScriptError`. Use `build_temp()` or the scoped runners:

```blood
let output = neotales.run_script.Deno.inline("console.log(Deno.args)")
    .args(["a"])
    .run_temp_output()?
let status = neotales.run_script.Python.inline("print(1)").run_temp_status()?
assert status == 0
```

`build_temp()` returns `(Option<TempScript>, Command)` (needs `std.sys.Fs`, `std.sys.Env`); the caller owns cleanup through the returned `TempScript`. `run_temp_output()` and `run_temp_status()` (plus `_with` variants taking `neotales.exec.CommandDefaults`) build, run, and always delete any temp file they created. Execution options set on the builder apply to temp runs too, so bound a hanging script with `timeout_ms`.

`Cmd` rejects newline-containing inline source, script arguments, and empty source at build time (an `invalid-argument` style error). File-backed adapters such as `Deno`, `Pwsh`, `Go`, `Fish`, and `Nushell` reject plain `build()` on inline source as unsupported; use the temp helpers.

## Set cwd, environment, stdin, and stdio on the builder

```blood
let cmd = neotales.run_script.Bash.file("run.sh")
    .cwd("/srv/app")
    .env_clear()
    .env("APP_MODE", "prod")
    .env_remove("LEGACY")
    .stdin_text("input")
    .timeout_ms(5000u64)
    .build()?
```

Builder execution options (`cwd`, `env`, `envs`, `env_remove`, `env_clear`, `stdin_bytes`, `stdin_text`, `timeout_ms`, `stdout`, `stderr`) are replayed onto every built command. Validation of environment keys and values stays with `neotales.exec.Command`. Defaults: inherit cwd and environment, empty stdin, no timeout, both streams piped.

## Resolve the program before clearing the environment

`new_command(runtime)` and the bare builder use the bare program name (`bash`, `nu`, `go`, and so on), resolved by the OS at spawn. If the child environment is cleared, resolve first with `neotales.exec.which`, honoring `Runtime.env_override_key(runtime)` (for example `COMSPEC` for `Cmd`, `POWERSHELL_EXE` for `PowerShell`, `RUN_<NAME>_EXE` for most others):

```blood
let runtime = neotales.run_script.Runtime.Deno
assert runtime.program() == "deno"
assert runtime.env_override_key() == "RUN_DENO_EXE"
assert neotales.run_script.Runtime.from_name("nu") == .Some(.Nushell)
```

## Capability table

| Capability | Supported |
| --- | --- |
| 28 runtimes, file / inline / script dispatch | Yes |
| Script args as argv, extra shell flags | Yes |
| `allow_all()` (Deno `-A`), `bypass()` (PowerShell) opt-ins | Yes |
| Temp-file materialization with scoped cleanup | Yes, `build_temp`, `run_temp_output`, `run_temp_status` |
| cwd, env, stdin, timeout, stdio options on the builder | Yes |
| Granting Deno permissions or PowerShell bypass by default | No, explicit opt-in only |
| Interpolating arguments into source text | No, by design |
