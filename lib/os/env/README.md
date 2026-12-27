# neotales.os.env

Expands environment templates and builds environment edits, with separate APIs for in-memory values and process environment changes.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/env --name neotales.os.env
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

**Pure Blood, no FFI.** `neotales.os.env` is 100% pure Blood: `MutableEnv.set_var` / `unset_var` and `ProcessEnv` / `Environment` edits are in-memory only and never call an OS environment API, so pure consumers need no `allow_ffi: true`. For OS-level `unsafe_set_var` / `unsafe_unset_var` / `unsafe_get_var`, use the separate opt-in package [`neotales.os.env.unsafe`](../env_unsafe/README.md), which carries the C FFI and requires `allow_ffi: true`.

## Licence

[MIT](../../../LICENSE.md)
