# neotales.os.env.unsafe

Opt-in C FFI for reading and mutating the real OS process environment, kept separate so pure `neotales.os.env` consumers never propagate `allow_ffi: true`.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/env_unsafe --name neotales.os.env.unsafe --allow-ffi
```

## What you can do 🌱

**Set, read, and unset a real OS variable.** ⚠️ These call `setenv` / `unsetenv` / `getenv` on Unix and `SetEnvironmentVariableW` / `GetEnvironmentVariableW` on Windows, so child processes and external C libraries observe the change. Call them only during single-threaded startup; otherwise prefer in-memory `neotales.os.env.MutableEnv` or an explicit child `Command.env(...)`.

```blood
pub fn set_process_path(path: str) needs { neotales.os.env.unsafe.Sys } fails { neotales.os.env.EnvError } {
    neotales.os.env.unsafe.unsafe_set_var("APP_PATH", path)?
    let current = neotales.os.env.unsafe.unsafe_get_var("APP_PATH")?
    neotales.os.env.unsafe.unsafe_unset_var("APP_PATH")?
    current ?? ""
}
```

Wire `Sys` at an authorized root:

```blood
provide { neotales.os.env.unsafe.Sys } {
    neotales.os.env.unsafe.unsafe_set_var("APP_MODE", "prod")?
    assert neotales.os.env.unsafe.unsafe_get_var("APP_MODE")? == .Some("prod")
    neotales.os.env.unsafe.unsafe_unset_var("APP_MODE")?
}
```

**Fail before the FFI boundary.** 🔍 Invalid keys (empty, `=`, or NUL) and NUL values fail with `neotales.os.env.EnvError` in Blood before any C call, and OS failures surface as redacted `OsError`, which never echoes a key or value.

## Licence

[MIT](../../../LICENSE.md)
