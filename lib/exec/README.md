# neotales.exec

Builds and runs external commands without shell evaluation, and searches `PATH` for executables.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/exec --name neotales.exec
```

## What you can do

**Run a command with argv arguments.** Captured nonzero exit codes are returned in `Output.code`. ⚙️

```blood
let output = neotales.exec.Command.new("blood").arg("--version").output()?
assert output.is_ok()
```

**Find one or every executable.** `WhichOptions` can override the path and platform rules.

```blood
let options = neotales.exec.WhichOptions.new()
    .with_windows(false)
    .prepend_path("/opt/bin")
let first = neotales.exec.which_with("tool", options)
let all = neotales.exec.which_all_with("tool", options)
let default_first = neotales.exec.which("blood")
let default_all = neotales.exec.which_all("blood")
```

Command execution needs `std.sys.Process`. PATH lookup needs `std.sys.Env` and `std.sys.Fs`.

## Licence

[MIT](../../LICENSE.md)
