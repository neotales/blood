# neotales.exec_script

Parses and runs the portable VaelShell (`vsh`) command language without invoking a shell, resolving external programs directly on PATH. Syntax is aligned with VaelShell for the subset this package supports; the legacy `.vrun` syntax was removed (see the [language guide](docs/vrun-guide.md)).

[![Neotales](https://github.com/neotales/blood/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/exec_script --name neotales.exec_script
```

## What you can do

**Run a script with explicit arguments.** ✨ `output` preserves a non-zero status as data instead of failing. Arguments passed via `Runner.arg(...)`/`Runner.args(...)` are visible as `$args` / `$args[0]`.

```blood
let out = neotales.exec_script.Runner.new()
    .env_clear()
    .arg("world")
    .output(r#"echo "hello $args[0]""#)?
assert out.is_ok()
assert out.text() == "hello world\n"
```

**VaelShell syntax.** 🔧 Declarations (`let`/`var`/`const`/`NAME :=`), strict `if`/`else if`/`else`, `for x in ... { ... }` over ranges, list literals, `$args`, and `$(...)` sources, `try { ... } catch (err) { ... }` with `$err.code`, arithmetic via `$(expr)`, predicates like `is-file` (plus `-f`/`-d`/… condition aliases), and the `print`/`println`/`eprint`/`eprintln`, `read-file`, and `glob` builtins.

```vsh
var total = 0
for n in 1..=3 { total = total + n }
try { false } catch (err) { println "failed: $err.code" }
println "total=$total host=$host.OS"
```

**Parse first, run second.** 🔍 `Runner.parse` and `Script.parse` return the `Script` AST for inspection; `Script.statements(script)` lists top-level statements.

```blood
let script = neotales.exec_script.Runner.parse("echo hi")?
assert script.statements().len() == 1u64
```

**Bound loops and output.** 🎚️ `timeout_ms`, `max_output_bytes`, and `max_loop_iterations` keep a script from running away. `no_timeout()` removes the timeout explicitly. Details in [recipes](docs/recipes.md), [reference](docs/reference.md), and the [language guide](docs/vrun-guide.md).

**Portable POSIX fallbacks.** 🧰 When no external executable resolves on the script `PATH`, 26 utilities run in-process: `echo`, `printf`, `cat`, `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`, `ls`, `stat`, `head`, `tail`, `wc`, `grep`, `basename`, `dirname`, `tee`, `env`, `sort`, `join`, `tr`, `rmdir`, `ln`, and `nohup`. Their option sets follow `vaelshell.posix`; file reads are bounded by `MAX_SCRIPT_READ_BYTES` and output respects `max_output_bytes`. See the [language guide](docs/vrun-guide.md) for each utility's supported forms.

## Licence

[MIT](../../LICENSE.md)
