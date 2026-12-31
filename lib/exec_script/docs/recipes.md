# neotales.exec_script recipes

This page covers the Blood-level runner API. For script syntax (quoting, expansion, arithmetic, control flow, builtins, redirects), read the [language guide](vrun-guide.md), which is the authoritative VaelShell-aligned syntax reference.

## Run a script and check its status

```blood
pub fn run_echo(name: str) -> neotales.exec_script.ScriptOutput needs { std.sys.Fs, std.sys.Env, std.sys.Process } fails { neotales.exec_script.ScriptError } {
    neotales.exec_script.Runner.new().arg(name).output(r#"echo "hello $args[0]""#)?
}
```

`Runner.output(source)` and `Runner.run(source)` (`run` fails when the script exits non-zero) need `std.sys.Fs`, `std.sys.Env`, and `std.sys.Process`, and fail with `ScriptError`. A script that exits non-zero still returns a `ScriptOutput`; check `is_ok()`, `text()`, `lines()`, `error_text()`, and `error_lines()`.

## Clear the environment, then set only what the script needs

```blood
let out = neotales.exec_script.Runner.new()
    .env_clear()
    .env("APP_MODE", "prod")
    .arg("world")
    .output(r#"echo "$APP_MODE $args[0]""#)?
assert out.text() == "prod world\n"
```

Clearing the environment can remove `PATH`. External commands are then not found and the in-process fallbacks (`echo`, `printf`, `cat`, `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`) are used where the guide documents them. Language builtins (`cd`, `pwd`, `cwd`, `pushd`, `popd`, `export`, `unset`, `true`, `false`, `dotenv`, `exit`, `print`, `println`, `eprint`, `eprintln`, `is-file`/`is-dir`/… predicates, `read-file`, `glob`) always take precedence. This is not a sandbox: scripts run external programs directly with the runner cwd and environment.

## Pass positional arguments

```blood
let out = neotales.exec_script.Runner.new()
    .args(["one", "two words"])
    .output(r#"for a in $args { echo "arg=$a" }; echo $args[1]"#)?
assert out.text() == "arg=one\narg=two words\ntwo words\n"
```

`arg` appends one argument, `args` appends a list. In scripts the arguments are the `$args` list: `$args[0]`, `$args[1]`, … index it, and `for x in $args { ... }` iterates it. The legacy `$1`/`$#`/`$@`/`$*`/`$0` forms were removed. `$LAST_EXIT_CODE` (also `$env.LAST_EXIT_CODE`) is the last completed status; `$PWD`/`$CWD` is the script directory; `$host.OS`, `$host.ARCH`, `$host.OS_FAMILY`, `$host.EXE_SUFFIX`, and `$host.PATH_SEP` are the read-only host facts. Assigning to a reserved name (`host`, `env`, `args`, `LAST_EXIT_CODE`, `PWD`, `CWD`) is a `ScriptError.RuntimeError`.

## Set cwd, timeout, and caps

```blood
let out = neotales.exec_script.Runner.new()
    .cwd("/srv/app")
    .timeout_ms(5000u64)
    .max_output_bytes(65536u64)
    .max_loop_iterations(10000u64)
    .output("for n in 1..=3 { echo $n }")?
assert out.text() == "1\n2\n3\n"
```

Default timeout constant: `DEFAULT_TIMEOUT_MS`. `get_timeout_ms(runner)` reads the configured value. `no_timeout()` clears it explicitly. Loop budgets are shared across nested loops; see `MAX_WALK_VISITS` and `MAX_PATTERN_BYTES` in [reference](reference.md).

## Parse without running

```blood
let script = neotales.exec_script.Runner.parse("echo hi; echo $(1 + 2)")?
assert script.statements().len() == 2u64
let tokens = neotales.exec_script.lex("echo hi")?
let total = neotales.exec_script.eval_arith_plain("1 + 2")?
assert total == 3i64
```

Walker-facing helpers: `lex(source)`, `Script.parse(source)`, free `parse_script(source)`, `eval_arith(expr, vars)`, `eval_arith_plain(expr)`. AST node counts are capped by `MAX_AST_NODES`.

## Use checked arithmetic from Blood

```blood
let vars: Map<str, str> = [("count", "5")]
assert neotales.exec_script.eval_arith("(count + 3) * 2", vars)? == 16i64
```

Arithmetic is signed 64-bit with no wrapping: overflow, division by zero, and shifts outside `0..63` fail with `ScriptError.ArithmeticError`. Inside scripts, arithmetic uses the `$(expr)` form (`$(1 + 2 * 3)`, `$($x + 1)`) and expression position in declarations (`let y = 1 + 2`); `$((...))` was removed and is rejected rather than evaluated.

## Capability table

| Capability | Supported |
| --- | --- |
| VaelShell parsing (lexer, parser, AST) | Yes, see the language guide |
| Builtins, fallbacks, `$args`, expansions, redirects, control flow | Yes, as documented in the guide |
| External programs found on the effective `PATH`, launched without a shell | Yes |
| Runner cwd, env, env-clear, args, timeout, output cap, loop budget | Yes |
| Bypassing `PATH` sandboxing, arbitrary POSIX shell features, legacy `.vrun` syntax | No. This is not a sandbox and not a POSIX shell |
| Recursive `**` glob | No, `*` and `?` per path component only (guide) |
