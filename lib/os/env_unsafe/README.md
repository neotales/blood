# neotales.os.env.unsafe

Opt-in C FFI for reading and mutating the real OS process environment, kept apart so pure consumers never need `allow_ffi: true`.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/env_unsafe --name neotales.os.env.unsafe
```

Add `Dep { name: "neotales.os.env.unsafe", allow_ffi: true }` (the `--allow-ffi` flag on the add line above is an alternative spelling). Wire `neotales.os.env.unsafe.Sys` at an authorized root only.

## What you can do

**Mutate the environment other code actually sees.** ⚠️ These functions call `setenv`/`unsetenv`/`getenv` on Unix and `SetEnvironmentVariableW`/`GetEnvironmentVariableW` on Windows. Child processes and C libraries observe the change, which is the point - and the hazard. See [recipes](docs/recipes.md).

```blood
provide { neotales.os.env.unsafe.Sys } {
    neotales.os.env.unsafe.unsafe_set_var("APP_MODE", "prod")?
    assert neotales.os.env.unsafe.unsafe_get_var("APP_MODE")? == .Some("prod")
    neotales.os.env.unsafe.unsafe_unset_var("APP_MODE")?
}
```

**Fail before the FFI boundary.** 🔍 Invalid keys (empty, `=`, or NUL) and NUL values fail with `neotales.os.env.EnvError` in Blood before any C call. OS failures surface as a redacted error that never echoes a key or value.

**Prefer the safe package first.** 🌿 For tests, PATH math, template expansion, and per-child variables, use [`neotales.os.env`](../env/README.md) in-memory APIs or `neotales.exec.Command.env(...)`. Read the [reference](docs/reference.md) for the full capability table.

## Licence

[MIT](../../../LICENSE.md)
