# neotales.exec_script

Parses and runs the portable `.vrun` command language without invoking a shell, resolving external programs directly on PATH.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/exec_script --name neotales.exec_script
```

## What you can do

**Run a script with explicit arguments.** ✨ `output` preserves a non-zero status as data instead of failing.

```blood
let out = neotales.exec_script.Runner.new()
    .env_clear()
    .arg("world")
    .output(r#"echo "hello $1""#)?
assert out.is_ok()
assert out.text() == "hello world\n"
```

**Parse first, run second.** 🔍 `Runner.parse` and `Script.parse` return the `Script` AST for inspection; `Script.statements(script)` lists top-level statements.

```blood
let script = neotales.exec_script.Runner.parse("echo hi")?
assert script.statements().len() == 1u64
```

**Bound loops and output.** 🎚️ `timeout_ms`, `max_output_bytes`, and `max_loop_iterations` keep a script from running away. `no_timeout()` removes the timeout explicitly. Details in [recipes](docs/recipes.md), [reference](docs/reference.md), and the [`.vrun` language guide](docs/vrun-guide.md).

## Licence

[MIT](../../LICENSE.md)
