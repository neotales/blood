# neotales.exec

Builds and runs external commands without shell evaluation, captures output with limits, chains pipelines, and searches PATH for executables.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/exec --name neotales.exec
```

## What you can do

**Run a command with argv, no shell.** ⚙️ Arguments are passed as argv, so spaces and shell metacharacters in a value stay data.

```blood
let output = neotales.exec.Command.new("blood").arg("--version").output()?
assert output.is_ok()
assert output.text().contains("blood")
```

**Capture with a ceiling and a timeout.** 🎚️ `max_output_bytes` caps each captured stream; exceeding it fails instead of buffering without bound.

```blood
let out = neotales.exec.Command.new("blood")
    .arg("--version")
    .timeout_ms(5000u64)
    .max_output_bytes(65536u64)
    .output()?
assert out.is_ok()
```

**Feed stdin and merge stderr when you mean to.** 🔀

```blood
let out = neotales.exec.Command.new("blood")
    .arg("--version")
    .stderr_to_stdout()
    .output()?
```

**Chain a pipeline, optionally with `pipefail`.** 🪢 By default only the last stage decides success. `pipefail(true)` fails on the first non-zero stage.

```blood
let out = neotales.exec.Pipeline.new()
    .pipe(neotales.exec.Command.new("blood").arg("--version"))
    .pipe(neotales.exec.Command.new("blood").arg("--version"))
    .pipefail(true)
    .output()?
```

**Find executables on PATH.** 🔎

```blood
let options = neotales.exec.WhichOptions.new().with_windows(false).prepend_path("/opt/bin")
let first = neotales.exec.which_with("tool", options)
let all = neotales.exec.which_all_with("tool", options)
let blood_path = neotales.exec.which("blood")
```

Details and capability tables: [recipes](docs/recipes.md) and [reference](docs/reference.md). Quoting help for display strings lives in [`neotales.args`](../args/README.md).

## Licence

[MIT](../../LICENSE.md)
