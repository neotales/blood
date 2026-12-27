# neotales.exec reference

Namespace: `neotales.exec`. Depends on `neotales.args`. Execution needs `std.sys.Process`; lookup needs `std.sys.Env` and `std.sys.Fs`; pipelines also need `std.tasks.Tasks` and `std.sys.Clock`.

## Command

Constructors: `Command.new(program)`, `Command.from_args(argv)`, `Command.parse(command_line) fails { ExecError }`.

Builders (each returns the command by value): `arg(a)`, `args(xs)`, `arg_if(cond, a)`, `arg_opt(opt)`, `arg_line(line)`, `cwd(dir)`, `env(key, value)`, `envs(pairs)`, `env_remove(key)`, `env_clear()`, `stdin_text(s)`, `stdin_bytes(bytes)`, `stdout(mode)`, `stderr(mode)`, `stderr_to_stdout()`, `timeout_ms(ms)`, `max_output_bytes(limit)`, `with_defaults(defaults)`.

Inspection: `program()`, `get_args()`, `get_cwd()`, `get_envs()`, `to_display_string()`, `log_entry(cmd)`.

Execution (need `std.sys.Process`, fail with `ExecError`): `output()`, `run()`, `status()`, `status_ok()`, `text()`, `bytes()`, `lines()`. Logged variants `output_logged()` and `run_logged()` additionally need `ExecLogger`.

`Command.pipe(next) -> Pipeline` starts a pipeline.

## Output

`Output.new()`, `Output.from_parts(code, stdout, stderr)`. Methods: `is_ok()`, `text()`, `lines()`, `error_text()`, `error_lines()`, `stdout_bytes()`, `stderr_bytes()`, `require_ok(program)`. Field `code: i32` is the exit code.

## Pipeline

`Pipeline.new()`, `pipe(cmd)`, `stdin_text(s)`, `stdin_bytes(bytes)`, `timeout_ms(ms)`, `max_output_bytes(limit)`, `pipefail(enabled)`, `stage_count()`. Execution: `output()`, `run()`, `status()`, `text()`, `bytes()` (need `std.sys.Process`, `std.tasks.Tasks`, `std.sys.Clock`).

Default rule: only the last stage exit code decides success, and an earlier stage failure cancels siblings and is reported. `pipefail(true)` instead fails with the first non-zero stage `NonZeroExit`. Empty pipeline fails with `ExecError.EmptyPipeline`.

## Defaults and stdio

`StdioMode`: `.Inherit`, `.Piped`, `.Null`, `.MergeStdout` (stderr only).

`CommandDefaults.new()` (no timeout, both streams piped), `with_timeout_ms(ms)`, `with_max_output_bytes(limit)`, `with_stdout(mode)`, `with_stderr(mode)`. Explicit command settings win over defaults. `0` means no timeout or the stdlib capture default, per method.

## Lookup

Free functions: `which(pattern)`, `which_all(pattern)`, `which_with(pattern, options)`, `which_all_with(pattern, options)`, `which_in(name, path_var, is_windows)`.

`WhichOptions.new()`, `with_path(path_var)`, `prepend_path(dir)`, `with_extensions(exts)`, `with_windows(is_windows)`.

`PathFinder.new()`, `add_dir(dir)`, `register(name, path)`, `forget(name)`, `with_paths(dirs, is_windows)`, `with_pathext(extensions)`, `find(name)` (needs `std.sys.Fs`, caches).

`Executables.new()`, `register(name, path)`, `register_if_absent(name, path) -> (Executables, bool)`, `unregister(name) -> (Executables, bool)`, `lookup(name)`, `contains(name)`, `len()`, `register_on(finder)`.

## Errors

`ExecError`: `.NotFound { program }`, `.SpawnFailed { program, message }`, `.NonZeroExit { program, code, stdout, stderr }`, `.Timeout { program }`, `.InvalidCommand { program, reason }`, `.IoError { program, message }`, `.EmptyPipeline`, `.Utf8Error { program }`. `ExecError.describe(err)` is redacted: sanitized program and kind only, never captured output or arguments. `NonZeroExit` retains captured bytes on the variant for destinations authorised to receive them.

## Logging

Service `ExecLogger` with layers `.Null`, `.Stderr`, `.Collect`, `.CollectBounded(max_entries)`. `LogEntry` is the redacted record; `EXEC_LOGGER_COLLECT_CAP` bounds collection.

## Not supported

- Shell parsing of `Command.parse` beyond splitting into argv (it uses `neotales.args` splitting; it is not a shell).
- Glob expansion, background jobs, or TTY allocation.
- Guaranteeing argv round-trip through `cmd.exe` from `to_display_string()`. For untrusted display strings use `neotales.args` `try_*_quote` forms.
