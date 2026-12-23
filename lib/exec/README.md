# exec (Blood)

Run external commands and pipelines with owned, chainable builders and
no shell evaluation, and locate executables on `PATH`. A Blood port of
[`neotales-exec`](https://github.com/neotales/rs-exec), built on
`std.sys.Process` (which handles spawning natively on Linux, macOS, and
Windows). Depends only on `args` (for `arg_line` splitting and display
joining).

```blood
namespace exec

let out = Command.new("blood").arg("--version").output()?
assert out.is_ok()
assert out.text().contains("blood")

let failed = Command.new("blood").arg("frobnicate").run()?
// fails ExecError.NonZeroExit { program, code, stdout, stderr }

let pipe = Pipeline.new()
    .stdin_text("hi")
    .pipe(Command.new("blood").arg("--version"))
    .pipe(Command.new("blood").arg("--version"))
assert pipe.output()?.is_ok()

let status = Command.new("git").args(["status", "--short"]).output()?

let pipe = Command.new("blood").arg("--version")
    .pipe(Command.new("blood").arg("--version"))
    .pipe(Command.new("blood").arg("--version"))
assert pipe.stage_count() == 3u64
assert pipe.output()?.is_ok()

assert which("blood") != .None
let found = which_in("tool", "/bin:/opt/bin", false)  // deterministic, needs Fs only
```

## Commands

- `Command.new(program)`, `Command.from_args(argv)` (first element is
  the program; empty argv fails at run time with `InvalidCommand`).
- Builder (each returns the command): `arg`, `args`, `arg_line`
  (split via `args.split`, quoting only), `cwd`, `env`, `envs`,
  `env_remove`, `env_clear`, `stdin_bytes`, `stdin_text`,
  `stdout(mode)`/`stderr(mode)` with `StdioMode` (`Inherit`, `Piped`
  — the default, `Null`), `timeout_ms`, and `with_defaults`
  (`CommandDefaults` in `defaults.blood`; explicit settings win).
- Getters: `program()`, `get_args()`, `get_cwd()`, `get_envs()`,
  `to_display_string()` (via `args.join`; display only, not shell-safe).
- Execution (all `needs { std.sys.Process }`, `fails { ExecError }`):
  - `output()` captures stdout+stderr and feeds any stdin bytes; a
    non-zero exit is data (`Output.code`), not a failure.
  - `status()` returns just the exit code.
  - `run()` is `output()` plus `NonZeroExit` on a non-zero code.
  - `text()` is `run()` plus strict-UTF-8 decoding (`Utf8Error`) and
    trimming of stdout.
- Environment semantics mirror `std.sys.Command`: it takes an exact
  replacement list, so once any `env`/`envs`/`env_remove`/`env_clear`
  call is made the child receives exactly the variables set here
  (`env_clear` starts from empty); making no environment calls lets
  the child inherit this process's environment unchanged. Resolve the
  program to an absolute path first (`which`) if it must survive a
  cleared environment on a platform whose spawn searches the child's
  `PATH`.
- Signals map to `128 + signal`; an unreportable status is `-1`.
  Captured stdout/stderr arrive from `std.sys` as lossy text, so byte
  identity is exact for valid UTF-8 output. A timeout kills the child
  and fails `Timeout`, losing partial output (the std run budget).

## Output and errors

- `Output { code, stdout, stderr }` with `is_ok()`, lossy `text()` /
  `error_text()`, `lines()` / `error_lines()` (`\n`/`\r\n` split, no
  trailing empty line), borrowed `stdout_bytes()` / `stderr_bytes()`,
  and `require_ok(program)` which fails `NonZeroExit` carrying the
  captured bytes.
- `ExecError`: `NotFound`, `SpawnFailed`, `NonZeroExit` (program,
  code, stdout, stderr), `Timeout`, `InvalidCommand`,
  `IoError` (pipe failures), `EmptyPipeline`, `Utf8Error`.
  `describe()` names only the program and kind — captured bytes never
  appear in it.

## Pipelines

`Pipeline.new()`, `pipe(cmd)`, `stdin_bytes`/`stdin_text` (fed to the
first stage), `stage_count()`, `output()`, `run()`. As a shortcut,
`Command.pipe(next)` starts a pipeline with that command as the first
stage and `next` as the second, so
`Command.new("a").pipe(Command.new("b")).pipe(Command.new("c"))`
chains ergonomically (further stages via `Pipeline.pipe`). Stages run
sequentially with buffered handoff — each stage runs to completion
and its captured stdout becomes the next stage's stdin bytes — which
cannot deadlock on a full pipe buffer on any OS, at the cost of
holding each stage's output in memory. Only the last stage's exit
code decides success. An empty pipeline fails `EmptyPipeline`.

## Finding executables

- `which(name)`: host `PATH` lookup (`needs { Env, Fs }`); on Windows
  also reads `PATHEXT` (valid `.EXT` entries only, defaulting to
  `.exe`, `.cmd`, `.bat`). A name containing a separator is checked
  directly.
- `which_in(name, path_var, is_windows)`: the same search with the
  path value and platform supplied explicitly — deterministic under
  `MemFs` on every host OS. `:` separates on Unix, `;` on Windows.
- `PathFinder`: configured directories (`with_paths`, `add_dir`,
  `with_pathext`), a success cache (misses are not cached; `forget`
  drops an entry), and `register(name, path)` overrides consulted
  before searching.
- `Executables`: an instance registry (`register`,
  `register_if_absent`, `lookup`, `unregister`) whose entries can be
  copied into a finder with `register_on`. (Blood services are
  instance-based here rather than a process-global registry.)
- A candidate must be a regular file with an executable bit where the
  filesystem tracks modes (a zero mode, as on `MemFs`, is accepted).

## Develop

```sh
blood test lib/exec
blood check lib/exec
blood lint lib/exec
```

The stdin path uses `std.sys.spawn_io` and therefore needs a real
process layer; the no-stdin paths also work under
`std.sys.Process.Test` (empty program name fails `InvalidCommand`,
everything else succeeds with empty output).
