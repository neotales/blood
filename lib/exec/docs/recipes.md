# neotales.exec recipes

Execution needs `std.sys.Process`. PATH lookup needs `std.sys.Env` and `std.sys.Fs`. Pipelines additionally need `std.tasks.Tasks` and `std.sys.Clock`; provide `std.tasks.PoolTasks` at the root alongside `std.sys.Host` (or `std.sys.Process.Test` in tests).

## Run and inspect the result

```blood
let out = neotales.exec.Command.new("blood").arg("--version").output()?
assert out.is_ok()
assert out.code == 0
assert out.text().contains("blood")
assert out.lines().len() > 0u64
```

`output()` returns captured nonzero exits as data in `Output.code`; it fails only when the program cannot be started, times out, exceeds a capture cap, or produces non-UTF-8 where text is required. Use `run()` when a nonzero exit should fail with `ExecError.NonZeroExit`, `status()` for just the code, `status_ok()` for a boolean, `text()` for stdout as text, `bytes()` for raw stdout bytes, and `lines()` for stdout split into lines. `require_ok` on `Output` converts a captured result into that failure.

## Pass arguments safely

```blood
let cmd = neotales.exec.Command.new("tool")
    .arg("--name")
    .arg("a value with spaces")
    .arg_if(true, "--verbose")
    .arg_opt(.Some("--id=001"))
```

Builders are `arg`, `args`, `arg_if(cond, a)`, `arg_opt(opt)`, and `arg_line(line)`; see [reference](reference.md). Never build a shell string from untrusted values and hand it to a shell; pass argv here, or quote with `neotales.args` (`try_posix_quote`, `try_powershell_quote`, `try_cmd_quote`) when a display string is genuinely required.

## Set the child environment exactly

```blood
let cmd = neotales.exec.Command.new("tool")
    .env_clear()
    .envs([("APP_MODE", "prod"), ("ROOT", "/opt/demo")])
    .env_remove("LEGACY")
    .cwd("/srv/app")
    .stdin_text("hello")
```

`env_clear()` starts from an empty environment. `env` sets one variable, `envs` sets pairs, and `env_remove` removes one. Invalid keys, empty program names, and NUL bytes fail validation rather than reaching the OS.

## Bound output and time

```blood
let defaults = neotales.exec.CommandDefaults.new()
    .with_timeout_ms(5000u64)
    .with_max_output_bytes(65536u64)
    .with_stdout(.Piped)
    .with_stderr(.Piped)
let out = neotales.exec.Command.new("blood").arg("--version").with_defaults(defaults).output()?
```

Explicit settings on the command win over `CommandDefaults`. A limit of `0` for `max_output_bytes` means the stdlib default cap (`std.sys.MAX_CAPTURE_BYTES`). ` timeout_ms(0)` means no timeout.

## Pipelines

```blood
let out = neotales.exec.Pipeline.new()
    .pipe(neotales.exec.Command.new("blood").arg("--version"))
    .pipe(neotales.exec.Command.new("blood").arg("--version"))
    .stdin_text("input")
    .timeout_ms(5000u64)
    .max_output_bytes(65536u64)
    .pipefail(true)
    .output()?
```

Semantics to rely on: each stage stdout feeds the next stage stdin; intermediate stderr is discarded; captured last-stage output is capped per stream at the tighter of the stage and pipeline limits; `pipefail(true)` reports the first non-zero stage instead of the last-stage-only rule. An empty pipeline fails with `ExecError.EmptyPipeline`. `Command.pipe(next)` starts a two-stage pipeline.

Stdin: `stdin_text` feeds UTF-8, `stdin_bytes` feeds raw bytes. `stderr_to_stdout()` is shorthand for merging stderr into stdout (`StdioMode.MergeStdout`, valid for stderr only; setting it on stdout fails at spawn time). `stdout(.Null)` and `stderr(.Null)` discard a stream; `.Inherit` passes it through.

## Find programs with `which` and `PathFinder`

```blood
assert neotales.exec.which("definitely-not-a-real-program-xyz123") == .None
let found = neotales.exec.which_in("sh", "/usr/bin:/bin", false)
let options = neotales.exec.WhichOptions.new()
    .with_path("/opt/bin:/usr/bin")
    .with_windows(false)
    .prepend_path("/opt/demo/bin")
let found = neotales.exec.which_with("tool", options)
assert found == .None || found.is_some()
```

`which_all` returns every match in order. `PathFinder` caches lookups and accepts explicit registrations: `register`, `add_dir`, `forget`, `with_paths`, and `with_pathext`. `Executables` is a named registry (`register`, `register_if_absent`, `unregister`, `lookup`, `contains`, `len`) that can also install its entries on a `PathFinder` with `register_on`.

Windows lookup honors `PATHEXT` spellings (`Path` and `PathExt` fallbacks are handled by `WhichOptions`); Unix lookup checks the executable bit, including through symlinks.

## Log command runs

`output_logged()` and `run_logged()` need an `ExecLogger` layer: `ExecLogger.Null`, `ExecLogger.Stderr`, `ExecLogger.Collect`, or `ExecLogger.CollectBounded(max_entries)` (cap constant `EXEC_LOGGER_COLLECT_CAP`). `Command.log_entry(cmd)` builds the redacted `LogEntry` without captured output.

## Capability table

| Capability | Supported |
| --- | --- |
| argv execution without a shell, cwd, stdin, per-child env | Yes |
| Captured output, `max_output_bytes`, `timeout_ms` | Yes |
| `stderr_to_stdout`, inherit/null/piped stdio modes | Yes |
| Multi-stage streaming pipelines, `pipefail`, pipeline caps | Yes |
| `which`, `which_all`, `WhichOptions`, `PathFinder`, `Executables` registry | Yes, platform rules included |
| Shell evaluation, glob expansion, background jobs | No. Use `neotales.exec_script` for the portable script language or `neotales.run_script` for a real interpreter |
| Interactive TTY or pty allocation | No, stdio modes only |
