# neotales.exec (Blood)

Run external commands and pipelines with owned, chainable builders and
no shell evaluation, and locate executables on `PATH`. A Blood port of
[`neotales-exec`](https://github.com/neotales/rs-exec), built on
`std.sys.Process` (which handles spawning natively on Linux, macOS, and
Windows). Captured stdout/stderr are the child's exact raw bytes (no
lossy UTF-8 decoding), multi-stage pipelines stream concurrently
between stages, and commands can be reported to a scoped `ExecLogger`
service. Depends only on `neotales.args` (for `arg_line` splitting and display
joining); everything else is Blood `std`.

## Install

This package lives at `lib/exec` in the `neotales/blood` workspace.
Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/exec
```

All symbols live in the `neotales.exec` namespace, and execution needs a process
layer: declare `needs { std.sys.Process }` on your functions and provide a
real implementation at the root (`provide { std.sys.Host }`) or in tests
(`provide { std.sys.Process.Test }`, where every non-empty program succeeds
with empty output). Streaming pipelines additionally need
`std.tasks.Tasks` (provide `std.tasks.PoolTasks` alongside the process
layer), and the `*_logged` variants need an `neotales.exec.ExecLogger` layer. The
examples below are written as a consumer in another namespace would write
them.

## Examples

### 1. Capture output — a non-zero exit is data

`output()` captures stdout and stderr, feeds any stdin bytes, and succeeds
even when the program exits non-zero: the exit code is reported in
`Output.code`, not raised. Capture is lossless raw bytes (via
`std.sys.run_bytes`, or `std.sys.IoChild` pipe draining when stdin is fed):
invalid UTF-8 comes back byte for byte in `Output.stdout`/`Output.stderr`.
Every capture path enforces the std capture cap of 128 MiB per stream
(`std.sys.MAX_CAPTURE_BYTES`): the `run_bytes` path stops at the std limit,
stdin-fed commands abort the child once a stream passes the cap, and
pipelines cap the last stage's stdout and every stage's stderr — beyond
the cap the run fails `IoError`. Use `status()` when you only want the code.

```blood
pub fn version() -> neotales.exec.Output needs { std.sys.Process } fails { neotales.exec.ExecError } {
    neotales.exec.Command.new("blood").arg("--version").output()?
}

test "capture output and status" {
    provide { std.sys.Host } {
        let out = version()?
        assert out.is_ok()
        assert out.text().contains("blood")
        assert out.lines().len() >= 1u64
        assert neotales.exec.Command.new("blood").arg("--version").status()? == 0
        assert neotales.exec.Command.new("blood").arg("frobnicate-xyz").output()?.code != 0
    }
}
```

### 2. Build the command — argv, cwd, environment, timeout, defaults

Builders take ownership (`move`) and return the command, so they chain; if
you store an intermediate command, rebind it (`let cmd = cmd.env_remove("B")`).
`arg_line` splits its line with `neotales.args.split` (quoting only — no expansion or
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
pub fn version_isolated() -> neotales.exec.Output needs { std.sys.Process, std.sys.Env, std.sys.Fs } fails { neotales.exec.ExecError } {
    let prog = neotales.exec.which("blood") ?? "blood"
    let defaults = neotales.exec.CommandDefaults.new().with_timeout_ms(5000u64).with_stderr(.Null)
    neotales.exec.Command.new(prog)
        .arg("--version")
        .env_clear()
        .env("DEMO_MARKER", "1")
        .cwd(".")
        .with_defaults(defaults)
        .output()?
}

pub fn describe_cmd() -> str {
    neotales.exec.Command.from_args(["git", "status", "--short"]).to_display_string()
}
// describe_cmd() == "git status --short" (display only, not shell-safe input)
```

**Parse a whole command line in one call.** `Command.parse(line)` splits
`line` with the strict `neotales.args.try_split` (quoting only, no expansion
or shell evaluation): the first token is the program and the rest are its
arguments. An empty or whitespace-only line, an empty first token, or an
unterminated quote fails `InvalidCommand` at parse time — the reason names
the failure kind and byte offset, never the input text:

```blood
pub fn parse_demo() -> neotales.exec.Command fails { neotales.exec.ExecError } {
    neotales.exec.Command.parse("git commit -m \"fix bug\"")?
}
// program() == "git", get_args() == ["commit", "-m", "fix bug"]
// Command.parse("")                  fails InvalidCommand ("empty command line")
// Command.parse("echo \"unterminated") fails InvalidCommand ("unterminated quote at byte ...")
```

### 3. Fail on non-zero exit — `run()` and `text()`

`run()` is `output()` plus a `NonZeroExit` failure carrying the captured
bytes; `text()` additionally decodes stdout as strict UTF-8 (`Utf8Error` on
invalid bytes) and trims it. Catch failures with `try`/`catch`, matching on
the `neotales.exec.ExecError` variants.

```blood
pub fn version_text() -> str needs { std.sys.Process } fails { neotales.exec.ExecError } {
    neotales.exec.Command.new("blood").arg("--version").text()?
}

test "run fails with NonZeroExit" {
    provide { std.sys.Host } {
        let tag = try {
            neotales.exec.Command.new("blood").arg("frobnicate-xyz").run()?
            "ran"
        } catch {
            neotales.exec.ExecError.NonZeroExit { code, .. } => "nonzero:${code}",
            _ => ?,
        }
        assert tag.contains("nonzero:")
        assert version_text()?.contains("blood")
    }
}
```

### 4. Chain stages with `Pipeline` — concurrent streaming

`Command.pipe(next)` starts a pipeline with that command as the first stage
and `next` as the second; further stages use `Pipeline.pipe`, and
`stdin_text`/`stdin_bytes` feed the first stage. Multi-stage pipelines
stream: every stage is spawned up front and run in its own forked task
(`std.tasks`), pumping stdout chunks into the next stage's stdin through
bounded channels (16 chunks of backpressure, never unbounded buffering)
while concurrently feeding stdin and draining stderr (slice-timed
`read_*_within`/`write_some` operations in a poll loop, with a monotonic
`Clock.now()` deadline per stage), so a stage producing far more than a
pipe buffer cannot deadlock the chain on Linux, macOS, or Windows. Stdin
is closed on EOF and on error; a failure in any stage cancels a
cancellation source shared by all stages — aborting siblings in both
directions, so a blocked downstream stage stops when an earlier stage
fails and an upstream producer stops when a downstream stage exits early
(`yes | head` terminates instead of pumping forever) — and the earliest
stage's real failure is reported. Intermediate stages are always captured (their
configured stdout mode is overridden so bytes can flow onward); the last
stage's configured modes apply. Only the last stage's exit code decides
success, so `run()` fails only when the last stage fails *or* an earlier
stage could not run at all; an empty pipeline fails `EmptyPipeline`.
Running a pipeline needs `std.tasks.Tasks` and `std.sys.Clock` in
addition to `std.sys.Process` (the clock drives per-stage deadlines;
`std.sys.Host` provides it, and `std.sys.Process.Test` bundles do not,
so provide `std.sys.Clock.Live` alongside `std.tasks.PoolTasks` there). Two cases use the sequential buffered handoff instead
(each stage runs to completion, its captured stdout the next stage's
stdin): a single-stage pipeline, and layers that cannot spawn natively
(`!std.sys.allows_native_spawn()`, such as `std.sys.Process.Test`, where
the pipeline goes straight to the sequential handoff and its
deterministic empty success). The fallback is gated on
`allows_native_spawn()`, never on the error kind: a real OS `EACCES`
(`Denied`) under a native layer is reported as `SpawnFailed` and is
never retried through a second spawn path. Every stage is also
validated (empty program, NULs, malformed environment keys) before any
stage is spawned, so a bad later stage cannot fire an earlier one.

```blood
pub fn piped() -> neotales.exec.Output needs { std.sys.Process, std.tasks.Tasks } fails { neotales.exec.ExecError } {
    neotales.exec.Command.new("blood").arg("--version")
        .pipe(neotales.exec.Command.new("blood").arg("--version"))
        .pipe(neotales.exec.Command.new("blood").arg("--version"))
        .stdin_text("hi")
        .run()?
}

test "pipeline stages" {
    provide { std.sys.Host, std.tasks.PoolTasks } {
        let pipe = neotales.exec.Pipeline.new()
            .stdin_text("hi")
            .pipe(neotales.exec.Command.new("blood").arg("--version"))
            .pipe(neotales.exec.Command.new("blood").arg("--version"))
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

`WhichOptions` tunes a lookup: `prepend_path(dir)` searches a directory
before `PATH`, `with_path(path_var)` replaces the host `PATH`,
`with_extensions(exts)` replaces the Windows suffix list (validated like
`PATHEXT`), and `with_windows(bool)` forces the platform rules (handy for
deterministic cross-platform tests). `which_with(name, options)` returns
the first match under those options and `which(name)` is
`which_with(name, WhichOptions.new())`. Both `which` and `which_with`
accept either a simple command name (e.g. `which("pwsh")` — a fast exact
lookup with no directory scanning) or a glob pattern (`*`, `?`, `[...]`,
e.g. `which("python*")` — returning the first match in exactly the same
search order as `which_all_with`, so `which("python*")` always agrees
with the first element of `which_all("python*")` when one exists);
`which_all(pattern)` /
`which_all_with(pattern, options)` return every match in search order,
deduplicated. Within each directory, glob matches are sorted
lexicographically by path (ASCII byte order), not by `extensions`
precedence; directories themselves are visited in search order.
A pattern may be an exact name or a glob (`*`, `?`, `[...]`;
case-insensitive on Windows; entries there must carry an allowed
extension and an extensionless pattern may match the stem, so `python*`
matches `python3.exe`). Glob searches are capped at 1024 pattern bytes,
10000 directory/entry visits, and 1024 results. A pattern containing a
separator bypasses `prepend_paths` and `PATH`: an exact one yields its
matching variants, a glob lists its parent directory against the leaf
pattern.

Windows explicit paths: for a path given explicitly (it contains a
separator), an *extensionless* name with no suffixed variant also matches
exactly as written — so `C:/tools/mybin` resolves to itself, matching
`CreateProcessW` on an explicit extensionless PE binary — but suffixed
variants are tried first, so `C:/tools/app` prefers `C:/tools/app.exe` when
both exist. A *bare* name found via a `PATH` entry never matches an
extensionless file, so one on `PATH` cannot shadow `name.exe`.

```blood
test "find executables" {
    provide { std.sys.MemFs } {
        std.sys.Fs.make_dir_all("/bin")?
        std.sys.Fs.write("/bin/tool", std.bytes.of_str("x"))?
        std.sys.Fs.make_dir_all("/opt")?
        std.sys.Fs.write("/opt/special", std.bytes.of_str("x"))?
        assert neotales.exec.which_in("tool", "/nope:/bin", false) == .Some("/bin/tool")
        assert neotales.exec.which_in("tool", "/opt", false) == .None

        let finder = neotales.exec.PathFinder.with_paths(["/bin"], false)
        assert finder.find("tool") == .Some("/bin/tool")
        let finder = finder.register("tool", "/opt/special")
        assert finder.find("tool") == .Some("/opt/special")

        let exes = neotales.exec.Executables.new().register("tool", "/opt/special")
        assert exes.lookup("tool") == .Some("/opt/special")
        let (exes, added) = exes.register_if_absent("other", "/bin/tool")
        assert added
        let finder = exes.register_on(neotales.exec.PathFinder.with_paths(["/bin"], false))
        assert finder.find("tool") == .Some("/opt/special")
    }
}
```

The last lookup resolves through the registry override (`/opt/special`),
not the `/bin` directory search, because `register_on` copies each binding
into the finder before any searching.

```blood
test "find with which options and globs" {
    provide { std.sys.MemFs, std.sys.Env.Test } {
        std.sys.Env.Test.set("PATH", "/bin:/opt/bin")
        std.sys.Fs.make_dir_all("/bin")?
        std.sys.Fs.write("/bin/tool", std.bytes.of_str("x"))?
        std.sys.Fs.write("/bin/other", std.bytes.of_str("x"))?
        std.sys.Fs.make_dir_all("/opt/bin")?
        std.sys.Fs.write("/opt/bin/tool", std.bytes.of_str("x"))?

        // prepend_path wins over PATH; with_path replaces PATH entirely.
        let opts = neotales.exec.WhichOptions.new().with_windows(false).prepend_path("/opt/bin")
        assert neotales.exec.which_with("tool", opts) == .Some("/opt/bin/tool")
        assert neotales.exec.which_all_with("tool", opts) == ["/opt/bin/tool", "/bin/tool"]
        assert neotales.exec.which_all_with("to*", opts) == ["/opt/bin/tool", "/bin/tool"]
        assert neotales.exec.which_all_with("/bin/to*", opts) == ["/bin/tool"]
        // `which_with` (and `which`) also accept globs, returning the
        // first `which_all_with` match; simple names like "tool" above
        // take the fast exact lookup with no directory scanning.
        assert neotales.exec.which_with("to*", opts) == .Some("/opt/bin/tool")
        assert neotales.exec.which_with("/bin/to*", opts) == .Some("/bin/tool")
        // which_all(pattern) is which_all_with with default options
        // (host PATH under host platform rules, Unix path shown).
        if !(std.os.target() is .Windows) {
            assert neotales.exec.which_all("tool") == ["/bin/tool", "/opt/bin/tool"]
        }
    }
}

test "windows explicit extensionless paths" {
    provide { std.sys.MemFs, std.sys.Env.Test } {
        std.sys.Fs.make_dir_all("C:/tools")?
        std.sys.Fs.write("C:/tools/mybin", std.bytes.of_str("x"))?
        std.sys.Fs.write("C:/tools/app", std.bytes.of_str("x"))?
        std.sys.Fs.write("C:/tools/app.exe", std.bytes.of_str("x"))?
        // Explicit extensionless paths match exactly...
        assert neotales.exec.which_in("C:/tools/mybin", "", true) == .Some("C:/tools/mybin")
        // ...but suffixed variants are preferred when both exist...
        assert neotales.exec.which_in("C:/tools/app", "", true) == .Some("C:/tools/app.exe")
        // ...and a bare PATH name never matches an extensionless file.
        assert neotales.exec.which_in("mybin", "C:/tools", true) == .None
    }
}
```

### 6. Inspect `Output` and errors without leaking captured bytes

`Output` fields `code`/`stdout`/`stderr` are plain data: `text()` and
`error_text()` are lossy, `lines()`/`error_lines()` split on `\n`/`\r\n`
with no trailing empty line, and `stdout_bytes()`/`stderr_bytes()` borrow
the captured bytes. `require_ok(program)` turns a non-zero `Output` into a
`NonZeroExit` failure carrying the bytes. `ExecError.describe()` names only
the (sanitized) program and kind — captured bytes, arguments, and
environment never appear in it, so it is safe to log.

```blood
pub fn output_demo() -> (bool, Vec<str>, str) {
    let out = neotales.exec.Output.from_parts(0, std.bytes.of_str("a\nb"), std.bytes.of_str("e1\ne2\n"))
    (out.is_ok(), out.lines(), out.error_text())
}

test "error describe never echoes output" {
    let err = neotales.exec.ExecError.NonZeroExit {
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

### 7. Log commands with the `ExecLogger` service

`Command.output_logged()` / `run_logged()` behave exactly like
`output()` / `run()`, except they first report the command to the scoped
`neotales.exec.ExecLogger` service (they need `{ std.sys.Process, ExecLogger }`;
the plain variants never touch it, so existing callers are unaffected).
Each report is a `LogEntry { program, args, cwd, display }` — `display`
is the human-readable joining, never shell-safe input. Provide one layer
at the root:

- `ExecLogger.Null` — no-op (the default choice when logging is off).
- `ExecLogger.Collect` — records every entry in a
  `Shared<Mutex<Vec<LogEntry>>>`; read them back in the same scope with
  `ExecLogger.entries()`. This is the layer tests should use.
- `ExecLogger.Stderr` — prints each display line to standard error via
  `std.sys.Stdio.eprintln`, after escaping newlines/carriage returns and
  replacing other C0/C1 controls, ANSI escapes, and Unicode bidi
  characters, so untrusted arguments cannot inject terminal or log
  lines (provide `std.sys.Stdio`, e.g. through `std.sys.Host`,
  alongside it); `entries()` stays empty.

```blood
test "logged commands are collected" {
    provide { std.sys.Host, neotales.exec.ExecLogger.Collect } {
        let out = neotales.exec.Command.new("blood").arg("--version").cwd(".").output_logged()?
        assert out.is_ok()
        let entries = neotales.exec.ExecLogger.entries()
        assert entries.len() == 1u64
        assert entries[0].program == "blood"
        assert entries[0].args == ["--version"]
        assert entries[0].cwd == "."
        assert entries[0].display.contains("--version")
    }
}

test "null logger records nothing" {
    provide { std.sys.Host, neotales.exec.ExecLogger.Null } {
        assert neotales.exec.Command.new("blood").arg("--version").run_logged()?.is_ok()
        assert neotales.exec.ExecLogger.entries() == []
    }
}
```

`Command.log_entry()` snapshots the same `LogEntry` without logging or
running anything, for callers that source their own reporting.

## API overview

- **`Command`** (`command.blood`): `new(program)`, `from_args(argv)` (first
  element is the program; empty argv fails at run time with
  `InvalidCommand`), `parse(command_line)` (`fails { ExecError }`: splits
  with the strict `neotales.args.try_split`, first token the program and
  the rest the arguments; an empty line, empty program token, or
  unterminated quote fails `InvalidCommand` immediately). Builders, each
  consuming and returning the command:
  `arg`, `args`, `arg_line` (split via `neotales.args.split`, quoting only), `cwd`,
  `env`, `envs`, `env_remove`, `env_clear`, `stdin_bytes`, `stdin_text`,
  `stdout(mode)`/`stderr(mode)` with `StdioMode` (`.Inherit`, `.Piped` —
  the default, `.Null`), `timeout_ms`, `with_defaults`, and `pipe(next)`.
  Getters: `program()`, `get_args()`, `get_cwd()`, `get_envs()`,
  `to_display_string()` (via `neotales.args.join`; display only, not shell-safe).
  Execution, all `needs { std.sys.Process } fails { ExecError }`:
  `output()` (non-zero exit is data; captured bytes are exact raw bytes),
  `status()` (exit code only), `run()` (`output()` plus `NonZeroExit`),
  `text()` (`run()` plus strict-UTF-8 decoding and trimming). Logged
  variants `output_logged()`/`run_logged()` additionally need
  `{ ExecLogger }` and report a `LogEntry` before running (see §7);
  `log_entry()` snapshots that entry without running.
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
  last two `needs { std.sys.Process, std.tasks.Tasks, std.sys.Clock } fails { ExecError }`,
  and an empty pipeline fails `EmptyPipeline`. Multi-stage pipelines
  stream concurrently between forked stage tasks (see §4); single-stage
  pipelines and layers without native spawn (`std.sys.Process.Test`) use
  the sequential buffered handoff.
- **`ExecLogger`** (`log.blood`): scoped service with
  `log_command(entry)` / `entries()`; `LogEntry { program, args, cwd,
  display }`. Layers: `ExecLogger.Null` (no-op), `ExecLogger.Collect`
  (records into a `Shared<Mutex<Vec<LogEntry>>>`, read back with
  `entries()` in the same scope), `ExecLogger.Stderr` (prints the display
  line via `std.sys.Stdio.eprintln`; needs `std.sys.Stdio`).
- **Finding executables** (`finder.blood`, `executables.blood`):
  `which(name)` needs `{ std.sys.Env, std.sys.Fs }` (on Windows it also
  reads `PATHEXT`, keeping only allowed executable suffixes — `.exe`,
  `.com`, `.cmd`, `.bat`, case-insensitive — and defaulting to those);
  `which_in(name, path_var, is_windows)` needs `{ std.sys.Fs }`. On
  Windows a bare name without an extension resolves via a `PATH` entry
  only via a configured suffix (an extensionless file there never
  shadows `name.exe`), while an explicit path (one containing a
  separator) also matches exactly as written when no suffixed variant
  exists — suffixed variants are tried first, so `C:/tools/app` prefers
  `C:/tools/app.exe`. A name with an extension resolves only when that
  extension is allowed, drive-relative (`C:foo`) and rooted (`\foo`)
  names are rejected, and `PathFinder.with_pathext` drops
  malformed/arbitrary entries the same way. A leading dot (`.tool`) is
  a dotfile, not an extension, so suffix probing still applies. Names
  containing NUL never resolve on any platform.
  `WhichOptions` (pub fields `prepend_paths`, `path_override`,
  `extensions`, `is_windows`): `new()`, `prepend_path(dir)`,
  `with_path(path_var)`, `with_extensions(exts)`, `with_windows(bool)`
  (each builder consumes and returns the options).
  `which(name)` is `which_with(name, WhichOptions.new())`;
  `which_with(name, options)` needs `{ std.sys.Env, std.sys.Fs }` —
  first match across `prepend_paths` then the effective `PATH`
  (`path_override` when set, else host `PATH`); explicit paths bypass
  both. Both `which` and `which_with` accept a simple command name
  (e.g. `which("pwsh")`, fast exact lookup, no directory scan) or a glob
  pattern (`*`, `?`, `[...]`, e.g. `which("python*")`, the first match of
  `which_all_with` in the same search order). `which_all(pattern)` is
  `which_all_with(pattern, WhichOptions.new())`, both needing
  `{ std.sys.Env, std.sys.Fs }` and
  returning every deduplicated match in search order: exact names yield
  all matching variants per directory (Windows suffixed variants in
  extension order; explicit extensionless paths last), and globs (`*`,
  `?`, `[...]`; case-insensitive on Windows, allowed-extension-gated
  there, stem matching for extensionless patterns; matches within each
  directory sorted lexicographically by path in ASCII byte order, not
  by `extensions` precedence) are capped at 1024
  pattern bytes, 10000 visits, and 1024 results. Separator-bearing
  patterns are handled directly (exact variants, or the parent
  directory listed against the leaf glob).
  `PathFinder`: `new()`, `with_paths(dirs, is_windows)`, `add_dir`,
  `with_pathext`, `register(name, path)`, `forget(name)`, and
  `find(mut finder, name)` needs `{ std.sys.Fs }` — overrides first, then
  the cache, then the configured directories. `Executables` (instance-based,
  no process-global registry): `new()`, `register`, `register_if_absent`,
  `lookup`, `contains`, `len`, `unregister`, and `register_on(finder)`
  (`register_if_absent` and `unregister` return `(Executables, bool)`). A candidate must
  be a regular file with an executable bit where the filesystem tracks
  modes (a zero mode, as on `MemFs`, is accepted); symbolic links are
  followed, so symlinked executables (`/usr/bin/sh`, most Homebrew/Nix
  binaries) resolve, while directories, dangling links, and loops do
  not. Results are returned as constructed from the search entry — a
  relative `PATH` entry yields a relative result; resolve it before
  changing the working directory.
- **Errors** (`error.blood`): `ExecError` is `NotFound`, `SpawnFailed`,
  `NonZeroExit` (program, code, stdout, stderr), `Timeout`,
  `InvalidCommand`, `IoError`, `EmptyPipeline`, `Utf8Error`; `describe()`
  reports only the program and kind. Signals map to `128 + signal`; an
  unreportable status is `-1`. Captured stdout/stderr are the child's exact
  raw bytes (`std.sys.run_bytes` / `IoChild` drains); only the
  `std.sys.Process.Test` fallback path converts through lossy text, where
  output is empty anyway. Process-group isolation depends on the path:
  stdin-fed commands and streaming pipeline stages spawn with
  `std.sys.SpawnOptions.piped()` (`own_group` plus `SIGPIPE` reset), so
  aborting or timing out kills the child's whole group on POSIX (its
  Job Object tree on Windows); only the no-stdin `run_bytes` path relies
  on the std run budget, whose group behaviour is std-internal. A
  grandchild that leaves the group (its own session/`setsid`) can still
  outlive its parent — wrap such children in their own supervisor if
  that matters. A timeout fails `Timeout` and loses partial output.

## Develop

```sh
blood test lib/exec
blood check lib/exec
blood lint lib/exec
```

Everything also works under `std.sys.Process.Test`: layers that cannot
spawn natively (`!std.sys.allows_native_spawn()`) fall back cleanly
(empty program name — and, like every invalid command, a malformed
environment key, NUL, or empty program — fails `InvalidCommand` before
any spawn or log entry; everything else succeeds with empty output,
stdin bytes ignored, pipelines sequential). Under a native layer a
`Denied` is a real `EACCES` and propagates as `SpawnFailed` with no
fallback retry.
Streaming pipelines additionally need `std.tasks.PoolTasks` provided
(even under `Process.Test`, where the sequential fallback runs).
`ExecLogger` layers are explicit: provide `ExecLogger.Null`,
`ExecLogger.Collect`, or `ExecLogger.Stderr` wherever `*_logged` runs.
