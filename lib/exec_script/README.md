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

## Install

This package lives at `lib/exec_script` in the `neotales/blood` workspace:

```blood
Package { name: "exec_script" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/exec_script`.
It depends on `args`, `dotenv`, `env`, and `exec` — add it and let
the fetcher resolve the workspace members.

`Runner.output` / `Runner.run` need
`{ std.sys.Fs, std.sys.Env, std.sys.Process }` and fail with
`ScriptError`. In tests, provide
`{ std.sys.MemFs, std.sys.Env.Test, std.sys.Process.Test }` for
fully deterministic, in-memory runs; on a host, provide
`std.sys.Host`.

## Examples

**Run a script with arguments and capture the output.** A cleared
environment still resolves the fallback utilities in-process:

```blood
test "greet" {
    provide { std.sys.Host } {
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
        assert out.lines() == ["hello world"]
    }
}
```

**Parse without running.** `Runner.parse` (alias `parse_script`)
needs no services and fails with typed `LexError` / `ParseError`s:

```blood
let script = Runner.parse("echo hi")?
assert script.statements().len() == 1u64
```

**Use positional arguments, defaults, and checked arithmetic.**
`${VAR:-def}` / `${VAR:=def}` follow the usual shell rules (`:=`
assigns); `$(( ... ))` is checked signed 64-bit arithmetic:

```blood
test "expansion" {
    provide { std.sys.MemFs, std.sys.Env.Test, std.sys.Process.Test } {
        let out = Runner.new().env_clear().args(["one", "", "two words"])
            .output(r#"
                echo $#
                echo ${MISSING:-fallback}
                echo $(( (2 + 3) * 4 ))
                printf '[%s]\n' "$@"
                false
                printf '%s %s\n' "$?" "$EXIT_CODE"
                "#)?
        assert out.text() == "3\nfallback\n20\n[one]\n[]\n[two words]\n1 1\n"
        assert eval_arith_plain("2 + 3 * 4")? == 14i64
    }
}
```

**Branch and loop.** Conditions are `true`/`false`, unary tests
(`-e -f -d -s -z -n -x -L`), numeric-aware comparisons, `!`/`&&`/`||`,
or a command pipeline; only whole unquoted words are keywords:

```blood
let out = Runner.new().env_clear().output(r#"
    x=2
    if $x == 1 { echo one } else if $x == 2 { echo two } else { echo other }
    for i in 1..4 { echo $i }
    i=0
    while $i < 3 {
        i=$(($i + 1))
        if $i == 2 { continue }
        echo $i
    }
    "#)?
assert out.text() == "two\n1\n2\n3\n1\n3\n"
```

**Redirect, pipe, and here-documents.** Redirections apply in
source order and open/truncate files before the command runs;
pipeline stages run with isolated environments (mutations inside a
stage do not leak out), and the last stage's status wins:

```blood
let out = Runner.new().env_clear().output(r#"
    cat <<EOF | cat
    os=$VAEL_OS
    EOF
    echo hidden 1>/dev/null
    echo visible
    "#)?
assert out.is_ok()
assert out.lines()[1] == "visible"
```

**Work with files portably** (fallback `mkdir`/`cp`/`mv`/`rm` run
identically on every OS; `/dev/null` discards writes and reads as
empty everywhere):

```blood
test "files" {
    provide { std.sys.MemFs, std.sys.Env.Test, std.sys.Process.Test } {
        std.sys.Fs.make_dir_all("/work")?
        let out = Runner.new().env_clear().cwd("/work").output(r#"
            echo first > out.txt
            echo second >> out.txt
            cat out.txt | cat
            "#)?
        assert out.text() == "first\nsecond\n"
        assert std.sys.Fs.read_text("/work/out.txt")? == "first\nsecond\n"
    }
}
```

**Treat non-zero exit as data — or as failure.** `output()` returns
the exit code in `ScriptOutput.code`; `run()` instead fails with
`ScriptError.RuntimeError` ("script exited with code N"). Caps
bound the run: `max_output_bytes` cuts each final stream (the
`*_truncated` flags say so; file redirections and pipeline
transport are never truncated), `max_loop_iterations` (default
100,000) fails `LoopLimitExceeded`, and `timeout_ms` fails
`Timeout`:

```blood
let failed = Runner.new().env_clear().output("exit 7")?
assert failed.code == 7
assert !failed.is_ok()
let capped = Runner.new().env_clear().max_output_bytes(3u64).output("echo hello")?
assert capped.text() == "hel"
assert capped.stdout_truncated
assert !capped.stderr_truncated
```

## API overview

- **`Runner`** (`runner.blood`): `Runner.new()`, then chain
  `cwd(dir)`, `env(k, v)`, `env_clear()`, `arg(a)`, `args(xs)`,
  `max_loop_iterations(n)`, `max_output_bytes(n)` (0/unset =
  unlimited), `timeout_ms(ms)` (0/unset = no bound).
  `Runner.parse(source) -> Script`, `Runner.output(source) ->
  ScriptOutput`, `Runner.run(source) -> ScriptOutput`. Free
  helpers: `parse_script`, `lex`, `eval_arith(expr, vars)`,
  `eval_arith_plain(expr)`.
- **`ScriptOutput`**: `code`, `stdout`, `stderr`,
  `stdout_truncated`, `stderr_truncated`, plus `is_ok()`, `text()`,
  `error_text()`, `lines()`, `error_lines()`.
- **`ScriptError`**: `LexError`, `ParseError`, `ArithmeticError`,
  `LoopLimitExceeded`, `Timeout`, `RuntimeError`, `IoError`,
  `Exec(exec.ExecError)`. `describe()` never echoes variable values.
- Read-only runtime facts are injected from the target platform
  (`std.os.target()` / host CPU), identically on every OS, and are
  never passed to child processes: `$VAEL_OS`
  (`linux`/`macos`/`windows`/…), `$VAEL_ARCH` (`x86_64`/`aarch64`),
  `$VAEL_OS_FAMILY` (`unix`/`windows`), `$VAEL_EXE_SUFFIX` (`.exe`
  on Windows, else empty), `$VAEL_PATH_SEP` (`\` or `/`).
  Assigning to them fails with `RuntimeError`.

## Language notes

- Statements are lists of pipelines joined by `&&`/`||`, separated
  by `;` or newlines; a leading `!` negates a pipeline.
- `for NAME in WORDS... { ... }` also accepts ranges (`1..9`,
  `1..=9`), `"$@"`, `lines < FILE`, `lines $(...)`, and
  `glob "PATTERN"`. `while COND { ... }` re-evaluates its condition.
- `switch (WORD) { case L[, L...]: ... default: ... }` (the
  brace-arm spelling `case L { ... }` is also accepted),
  `fallthrough`, and `try { ... } catch [CODE ...] { ... }`
  handlers. `break`/`continue` outside a binding construct are
  parse errors.
- Arithmetic is checked signed 64-bit: overflow, division/remainder
  by zero, and `i64::MIN / -1` are `ArithmeticError`s;
  `-9223372036854775808` is a valid literal.
- `${VAR:-def}`, `${VAR-def}`, `${VAR:=def}`, `${VAR:?msg}`,
  `${VAR:+alt}` (and `:` alone) follow the usual shell rules.
  Standalone `"$@"` is the one multi-word expansion.
- Redirections: `>`, `>>`, `2>`, `2>>`, `<`, `2>&1`, `1>&2`, `&>`,
  `&>>`, `<<<`, and here-documents `<<EOF` / `<<'EOF'`.
- Builtins: `cd`, `pwd`/`cwd`, `pushd`, `popd`, `export`, `unset`,
  `true`, `false`, `set` (`-e`/`+e` fail-fast), `shift`, `test`/`[`,
  `:` and `dotenv [FILE ...]` (parsed with the workspace `dotenv`
  package, default `.env`). Command-scoped `NAME=VALUE cmd ...`
  does not mutate the enclosing environment.
- Not supported (by design, as upstream): user functions, modules,
  a REPL, background jobs, process substitution, and recursive `**`
  globs. A runner is not a sandbox.

## Develop

```sh
blood test lib/exec_script
blood check lib/exec_script
blood lint lib/exec_script
```

## Licence

MIT (see repository `LICENSE.md`).
