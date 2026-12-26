# neotales.os.env

Expands environment templates and builds environment edits, with separate APIs for in-memory values and process environment changes.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.0 --path lib/os/env
```

## What you can do 🌱

**Expand against an in-memory environment.** `MutableEnv` edits only its own values; it does not change the parent process.

```blood
provide { std.sys.Env.Test, neotales.os.env.MutableEnv.Live } {
    neotales.os.env.MutableEnv.set("ROOT", "/opt/demo")?
    let value = neotales.os.env.expand(r#"${ROOT}/bin"#, neotales.os.env.MutableEnv.snapshot())?
    assert value == "/opt/demo/bin"
    neotales.os.env.MutableEnv.unset("ROOT")?
}
```

**Read or change the process environment explicitly.** These `unsafe_*` functions mutate or read OS state and require the OS environment service.

```blood
pub fn set_process_path(path: str) needs { neotales.os.env.Sys } fails { neotales.os.env.EnvError } {
    neotales.os.env.unsafe_set_var("APP_PATH", path)?
    let current = neotales.os.env.unsafe_get_var("APP_PATH")?
    neotales.os.env.unsafe_unset_var("APP_PATH")?
}
```

## Licence

[MIT](../../../LICENSE.md)
