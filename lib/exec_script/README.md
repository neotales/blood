# exec_script (Blood)

Parse and run portable `.vrun` command scripts without invoking a shell.
A Blood port of
[`neotales-exec-script`](https://github.com/neotales/rs-exec/tree/dev/exec-script)
with the same core language: comments, quoting and `$VAR`/`${VAR:-def}`
expansion, `$1..$9`, `$@`, `$#`, `$?`/`$EXIT_CODE`, arithmetic
`$(( ... ))`, command substitution `$( ... )`, pipelines, `&&`/`||`
chains, negation, redirections (including `2>&1` and here-documents),
and `if`/`for`/`while`/`switch`/`try` control flow. External commands
run through the workspace `exec` package; when no executable is found
on the script `PATH`, portable fallback utilities (`echo`, `print`,
`printf`, `cat`, `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`)
run in-process, so scripts behave the same on Linux, macOS, and Windows.

```blood
namespace exec_script

let out = Runner.new()
    .env_clear()
    .arg("world")
    .output(r#"
        export GREETING="hello"
        for name in "$@" {
            echo "$GREETING $name"
        }
        "#)?
assert out.is_ok()
assert out.text().trim() == "hello world"
```

## Runner

- `Runner.new()`, then chain: `cwd(dir)`, `env(k, v)`, `env_clear()`,
  `arg(a)`, `args(xs)`, `max_loop_iterations(n)` (default 100,000),
  `max_output_bytes(n)`, `timeout_ms(ms)`.
- `Runner.parse(source) -> Script`: parse without running.
- `Runner.output(source) -> ScriptOutput`: run and capture; a non-zero
  exit is data (`code`), not a failure.
- `Runner.run(source) -> ScriptOutput`: like `output`, but fails when
  the exit code is non-zero.
- All three run functions need `{ std.sys.Fs, std.sys.Env, std.sys.Process }`
  and fail with `ScriptError` (`LexError`, `ParseError`,
  `ArithmeticError`, `LoopLimitExceeded`, `Timeout`, `RuntimeError`,
  `IoError`, `Exec(exec.ExecError)`). In tests, provide
  `{ std.sys.MemFs, std.sys.Env.Test, std.sys.Process.Test }` for fully
  deterministic, in-memory runs.
- `ScriptOutput`: `code`, `stdout`, `stderr`, `stdout_truncated`,
  `stderr_truncated`, plus `is_ok()`, `text()`, `error_text()`,
  `lines()`, `error_lines()`. Output caps apply per final stream only;
  pipeline transport and file redirections are never truncated.
- Multi-stage pipeline stages run with isolated environments: mutations
  inside a stage do not leak to the enclosing script. The last stage's
  status is the pipeline status.

Read-only runtime facts are injected into script scope from the target
platform (`std.os.target()` / host CPU), identically on every OS:
`$VAEL_OS` (`linux`/`macos`/`windows`/…), `$VAEL_ARCH` (`x86_64`/
`aarch64`), `$VAEL_OS_FAMILY` (`unix`/`windows`), `$VAEL_EXE_SUFFIX`
(`.exe` on Windows, else empty), and `$VAEL_PATH_SEP` (`\` or `/`).
Assigning to them fails. They are never passed to child processes.

## Language notes

- Statements are lists of pipelines joined by `&&`/`||`, separated by
  `;` or newlines; a leading `!` negates a pipeline. Only whole
  unquoted words are keywords (`"if"` names a command).
- `if COND { ... } else if COND { ... } else { ... }` — conditions are
  `true`/`false`, unary tests (`-e -f -d -s -z -n -x -L`), comparisons
  (`== != < <= > >=`, numeric-aware like the Rust spec), `!`/`&&`/`||`,
  or a command pipeline. `for NAME in WORDS... { ... }` also accepts
  ranges (`1..9`, `1..=9`), `"$@"`, `lines < FILE`, `lines $(...)`, and
  `glob "PATTERN"`. `while COND { ... }` re-evaluates its condition.
- `switch (WORD) { case L[, L...]: ... default: ... }` (the brace-arm
  spelling `case L { ... }` is also accepted), `fallthrough`, and
  `try { ... } catch [CODE ...] { ... }` handlers. `break`/`continue`
  outside a binding construct are parse errors.
- Arithmetic is checked signed 64-bit: overflow, division/remainder by
  zero, and `i64::MIN / -1` are `ArithmeticError`s; `-9223372036854775808`
  is a valid literal.
- `${VAR:-def}`, `${VAR-def}`, `${VAR:=def}`, `${VAR:?msg}`,
  `${VAR:+alt}` (and `:` alone) follow the usual shell rules; `:=`
  assigns. Standalone `"$@"` is the one multi-word expansion.
- Redirections apply in source order, opening/truncating files before
  the command runs: `>`, `>>`, `2>`, `2>>`, `<`, `2>&1`, `1>&2`, `&>`,
  `&>>`, `<<<`, and here-documents `<<EOF` / `<<'EOF'`. `/dev/null`
  discards writes and reads as empty on every platform.
- Builtins: `cd`, `pwd`/`cwd`, `pushd`, `popd`, `export`, `unset`,
  `true`, `false`, `set` (`-e`/`+e` fail-fast), `shift`, `test`/`[`,
  `:` and `dotenv [FILE ...]` (parsed with the workspace `dotenv`
  package, default `.env`). Command-scoped `NAME=VALUE cmd ...` does
  not mutate the enclosing environment.
- Not supported (by design, as upstream): user functions, modules, a
  REPL, background jobs, process substitution, and recursive `**`
  globs. A runner is not a sandbox.

## Develop

```sh
blood test lib/exec_script
blood check lib/exec_script
blood lint lib/exec_script
```

## Licence

MIT (see repository `LICENSE.md`).
