# exec (Blood)

Run external commands and pipelines with owned, chainable builders and
no shell evaluation, and locate executables on `PATH`. A Blood port of
[`neotales-exec`](https://github.com/neotales/rs-exec), built on
`std.sys.Process` (which handles spawning natively on Linux, macOS, and
Windows). Depends only on `args` (for `arg_line` splitting and display
joining); everything else is Blood `std`.

## Install

This package lives at `lib/exec` in the `neotales/blood` workspace.
Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/exec
```

All symbols live in the `exec` namespace, and execution needs a process
layer: declare `needs { std.sys.Process }` on your functions and provide a
real implementation at the root (`provide { std.sys.Host }`) or in tests
(`provide { std.sys.Process.Test }`, where every non-empty program succeeds
with empty output). The examples below are written as a consumer in another
namespace would write them.

## Examples

### 1. Capture output — a non-zero exit is data

`output()` captures stdout and stderr, feeds any stdin bytes, and succeeds
even when the program exits non-zero: the exit code is reported in
`Output.code`, not raised. Use `status()` when you only want the code.

```blood
pub fn version() -> exec.Output needs { std.sys.Process } fails { exec.ExecError } {
    exec.Command.new("blood").arg("--version").output()?
}

test "capture output and status" {
    provide { std.sys.Host } {
        let out = version()?
        assert out.is_ok()
        assert out.text().contains("blood")
        assert out.lines().len() >= 1u64
        assert exec.Command.new("blood").arg("--version").status()? == 0
        assert exec.Command.new("blood").arg("frobnicate-xyz").output()?.code != 0
    }
}
```

### 2. Build the command — argv, cwd, environment, timeout, defaults

Builders take ownership (`move`) and return the command, so they chain; if
you store an intermediate command, rebind it (`let cmd = cmd.env_remove("B")`).
`arg_line` splits its line with `args.split` (quoting only — no expansion or
shell evaluation, so nothing is ever re-parsed by a shell). Environment
semantics mirror `std.sys.Command`: it takes an exact replacement list, so
once any `env`/`envs`/`env_remove`/`env_clear` call is made the child
receives exactly the variables set here (`env_clear` starts from empty);
making no environment calls lets the child inherit this process's
environment unchanged. Resolve the program to an absolute path first
(`which`) if it must survive a cleared environment on a platform whose
spawn searches the child's `PATH`. Settings made directly on a command win
over `CommandDefaults` supplied with `with_defaults`.

```blood
pub fn version_isolated() -> exec.Output needs { std.sys.Process, std.sys.Env, std.sys.Fs } fails { exec.ExecError } {
    let prog = exec.which("blood") ?? "blood"
    let defaults = exec.CommandDefaults.new().with_timeout_ms(5000u64).with_stderr(.Null)
    exec.Command.new(prog)
        .arg("--version")
        .env_clear()
        .env("DEMO_MARKER", "1")
        .cwd(".")
        .with_defaults(defaults)
        .output()?
}

pub fn describe_cmd() -> str {
    exec.Command.from_args(["git", "status", "--short"]).to_display_string()
}
// describe_cmd() == "git status --short" (display only, not shell-safe input)
```

### 3. Fail on non-zero exit — `run()` and `text()`

`run()` is `output()` plus a `NonZeroExit` failure carrying the captured
bytes; `text()` additionally decodes stdout as strict UTF-8 (`Utf8Error` on
invalid bytes) and trims it. Catch failures with `try`/`catch`, matching on
the `exec.ExecError` variants.

```blood
pub fn version_text() -> str needs { std.sys.Process } fails { exec.ExecError } {
    exec.Command.new("blood").arg("--version").text()?
}

test "run fails with NonZeroExit" {
    provide { std.sys.Host } {
        let tag = try {
            exec.Command.new("blood").arg("frobnicate-xyz").run()?
            "ran"
        } catch {
            exec.ExecError.NonZeroExit { code, .. } => "nonzero:${code}",
            _ => ?,
        }
        assert tag.contains("nonzero:")
        assert version_text()?.contains("blood")
    }
}
```

### 4. Chain stages with `Pipeline`

`Command.pipe(next)` starts a pipeline with that command as the first stage
and `next` as the second; further stages use `Pipeline.pipe`, and
`stdin_text`/`stdin_bytes` feed the first stage. Stages run sequentially
with buffered handoff — each stage runs to completion and its captured
stdout becomes the next stage's stdin bytes — which cannot deadlock on a
full pipe buffer on any OS, at the cost of holding each stage's output in
memory. Only the last stage's exit code decides success, so `run()` fails
only when the last stage fails; an empty pipeline fails `EmptyPipeline`.

```blood
pub fn piped() -> exec.Output needs { std.sys.Process } fails { exec.ExecError } {
    exec.Command.new("blood").arg("--version")
        .pipe(exec.Command.new("blood").arg("--version"))
        .pipe(exec.Command.new("blood").arg("--version"))
        .stdin_text("hi")
        .run()?
}

test "pipeline stages" {
    provide { std.sys.Host } {
        let pipe = exec.Pipeline.new()
            .stdin_text("hi")
            .pipe(exec.Command.new("blood").arg("--version"))
            .pipe(exec.Command.new("blood").arg("--version"))
        assert pipe.stage_count() == 2u64
        assert pipe.output()?.is_ok()
        assert piped()?.is_ok()
    }
}
```

### 5. Find executables — `which`, `PathFinder`, `Executables`

`which(name)` searches the host `PATH` (and `PATHEXT` on Windows);
`which_in(name, path_var, is_windows)` takes the search path and platform
explicitly, so it is deterministic under `MemFs` on every host OS. A name
containing a separator is checked directly instead of searched. A
`PathFinder` adds configured directories, per-name `register` overrides, and
a success cache (misses are not cached); an `Executables` registry records
explicit name-to-path bindings that `register_on` copies into a finder.

```blood
test "find executables" {
    provide { std.sys.MemFs } {
        std.sys.Fs.make_dir_all("/bin")?
        std.sys.Fs.write("/bin/tool", std.bytes.of_str("x"))?
        std.sys.Fs.make_dir_all("/opt")?
        std.sys.Fs.write("/opt/special", std.bytes.of_str("x"))?
        assert exec.which_in("tool", "/nope:/bin", false) == .Some("/bin/tool")
        assert exec.which_in("tool", "/opt", false) == .None

        let finder = exec.PathFinder.with_paths(["/bin"], false)
        assert finder.find("tool") == .Some("/bin/tool")
        let finder = finder.register("tool", "/opt/special")
        assert finder.find("tool") == .Some("/opt/special")

        let exes = exec.Executables.new().register("tool", "/opt/special")
        assert exes.lookup("tool") == .Some("/opt/special")
        let (exes, added) = exes.register_if_absent("other", "/bin/tool")
        assert added
        let finder = exes.register_on(exec.PathFinder.with_paths(["/bin"], false))
        assert finder.find("tool") == .Some("/opt/special")
    }
}
```

The last lookup resolves through the registry override (`/opt/special`),
not the `/bin` directory search, because `register_on` copies each binding
into the finder before any searching.

### 6. Inspect `Output` and errors without leaking captured bytes

`Output` fields `code`/`stdout`/`stderr` are plain data: `text()` and
`error_text()` are lossy, `lines()`/`error_lines()` split on `\n`/`\r\n`
with no trailing empty line, and `stdout_bytes()`/`stderr_bytes()` borrow
the captured bytes. `require_ok(program)` turns a non-zero `Output` into a
`NonZeroExit` failure carrying the bytes. `ExecError.describe()` names only
the program and kind — captured bytes never appear in it, so it is safe to
log.

```blood
pub fn output_demo() -> (bool, Vec<str>, str) {
    let out = exec.Output.from_parts(0, std.bytes.of_str("a\nb"), std.bytes.of_str("e1\ne2\n"))
    (out.is_ok(), out.lines(), out.error_text())
}

test "error describe never echoes output" {
    let err = exec.ExecError.NonZeroExit {
        program: "blood",
        code: 2,
        stdout: std.bytes.of_str("secret-out"),
        stderr: std.bytes.of_str("secret-err"),
    }
    let text = err.describe()
    assert text.contains("blood")
    assert !text.contains("secret")
}
```

## API overview

- **`Command`** (`command.blood`): `new(program)`, `from_args(argv)` (first
  element is the program; empty argv fails at run time with
  `InvalidCommand`). Builders, each consuming and returning the command:
  `arg`, `args`, `arg_line` (split via `args.split`, quoting only), `cwd`,
  `env`, `envs`, `env_remove`, `env_clear`, `stdin_bytes`, `stdin_text`,
  `stdout(mode)`/`stderr(mode)` with `StdioMode` (`.Inherit`, `.Piped` —
  the default, `.Null`), `timeout_ms`, `with_defaults`, and `pipe(next)`.
  Getters: `program()`, `get_args()`, `get_cwd()`, `get_envs()`,
  `to_display_string()` (via `args.join`; display only, not shell-safe).
  Execution, all `needs { std.sys.Process } fails { ExecError }`:
  `output()` (non-zero exit is data), `status()` (exit code only), `run()`
  (`output()` plus `NonZeroExit`), `text()` (`run()` plus strict-UTF-8
  decoding and trimming).
- **`CommandDefaults`** (`defaults.blood`): `new()`, `with_timeout_ms`,
  `with_stdout`, `with_stderr` — applied by `Command.with_defaults`, with
  explicit per-command settings winning.
- **`Output`** (`output.blood`): pub fields `code: i32`, `stdout: Vec<u8>`,
  `stderr: Vec<u8>`; `new()`, `from_parts(code, stdout, stderr)`, `is_ok()`,
  lossy `text()`/`error_text()`, `lines()`/`error_lines()`,
  `stdout_bytes()`/`stderr_bytes()`, and `require_ok(program)` (consumes the
  output, `fails { ExecError }`).
- **`Pipeline`** (`pipeline.blood`): `new()`, `pipe(cmd)`,
  `stdin_bytes`/`stdin_text`, `stage_count()`, `output()`, `run()` — the
  last two `needs { std.sys.Process } fails { ExecError }`, and an empty
  pipeline fails `EmptyPipeline`.
- **Finding executables** (`finder.blood`, `executables.blood`):
  `which(name)` needs `{ std.sys.Env, std.sys.Fs }` (on Windows it also
  reads `PATHEXT`, valid `.EXT` entries only, defaulting to `.exe`, `.cmd`,
  `.bat`); `which_in(name, path_var, is_windows)` needs `{ std.sys.Fs }`.
  `PathFinder`: `new()`, `with_paths(dirs, is_windows)`, `add_dir`,
  `with_pathext`, `register(name, path)`, `forget(name)`, and
  `find(mut finder, name)` needs `{ std.sys.Fs }` — overrides first, then
  the cache, then the configured directories. `Executables` (instance-based,
  no process-global registry): `new()`, `register`, `register_if_absent`,
  `lookup`, `contains`, `len`, `unregister`, and `register_on(finder)`
  (`register_if_absent` and `unregister` return `(Executables, bool)`). A candidate must
  be a regular file with an executable bit where the filesystem tracks
  modes (a zero mode, as on `MemFs`, is accepted).
- **Errors** (`error.blood`): `ExecError` is `NotFound`, `SpawnFailed`,
  `NonZeroExit` (program, code, stdout, stderr), `Timeout`,
  `InvalidCommand`, `IoError`, `EmptyPipeline`, `Utf8Error`; `describe()`
  reports only the program and kind. Signals map to `128 + signal`; an
  unreportable status is `-1`. Captured stdout/stderr arrive from `std.sys`
  as lossy text, so byte identity is exact for valid UTF-8 output. A timeout
  kills the child and fails `Timeout`, losing partial output (the std run
  budget).

## Develop

```sh
blood test lib/exec
blood check lib/exec
blood lint lib/exec
```

The stdin path uses `std.sys.spawn_io` and therefore needs a real process
layer; the no-stdin paths also work under `std.sys.Process.Test` (empty
program name fails `InvalidCommand`, everything else succeeds with empty
output).
