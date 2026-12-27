# neotales.exec_script

Parses and runs portable command scripts without invoking a shell.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/exec_script --name neotales.exec_script
```

## What you can do

**Run a script with explicit arguments.** `output` preserves a non-zero status as data. ✨

```blood
let out = Runner.new()
    .env_clear()
    .arg("world")
    .output(r#"echo "hello $1""#)?
assert out.is_ok()
assert out.text() == "hello world\n"
```

Set `allow_ffi: true` on this dependency. This is not a sandbox. Read the [`.vrun` language guide](docs/vrun-guide.md) for syntax, builtins, and fallback utilities.

## Licence

[MIT](../../LICENSE.md)
