# neotales.os.env.unsafe recipes

## Safe mutation versus unsafe mutation

The pure package `neotales.os.env` never calls an OS environment API. This package is the only place in the pair that does.

| Need | Use | Why |
| --- | --- | --- |
| Store a value for Blood code in this process | `neotales.os.env.MutableEnv` (`set_var`/`unset_var` there) | Thread-safe view, no FFI, no `allow_ffi` |
| Pass a value to one child process | `neotales.exec.Command.env(key, value)` | Scoped to that child, exact-environment control |
| Let a C library (through `getenv`) or a child that inherits the environment see a value | `unsafe_set_var` here | Only route that changes process-global state |
| Read what a C library would read after mutation | `unsafe_get_var` here | Reads the live OS environment, not a snapshot |

Why the split exists:

- Thread safety: `setenv` and `unsetenv` mutate process-global state. There is no lock in C that protects code outside this package, and a concurrent `getenv` in another thread or library can observe a partially updated environment. Call these functions during single-threaded startup, before worker threads and before loading libraries that read the environment.
- Capability isolation: FFI is granted per package. Pure consumers of `neotales.os.env` never propagate `allow_ffi: true`. Only a root that wires `Sys` here opts in.
- Purity: the safe package can be unit tested with fixed environments and explicit platforms. This package cannot: its results depend on host process state.

## Set, read, and unset at startup

```blood
pub fn set_process_path(path: str) needs { neotales.os.env.unsafe.Sys } fails { neotales.os.env.EnvError } {
    neotales.os.env.unsafe.unsafe_set_var("APP_PATH", path)?
    let current = neotales.os.env.unsafe.unsafe_get_var("APP_PATH")?
    neotales.os.env.unsafe.unsafe_unset_var("APP_PATH")?
    current ?? ""
}
```

`unsafe_get_var` returns `.Some(value)` for a present variable (including an empty value) and `.None` when absent. All three functions fail with `neotales.os.env.EnvError` for an invalid key, a NUL in the value, or an OS failure. Error descriptions never echo the key or value.

## Restore the previous value

There is no transaction API. Save the old value yourself:

```blood
pub fn with_app_mode(mode: str) needs { neotales.os.env.unsafe.Sys } fails { neotales.os.env.EnvError } {
    let previous = neotales.os.env.unsafe.unsafe_get_var("APP_MODE")?
    neotales.os.env.unsafe.unsafe_set_var("APP_MODE", mode)?
    match previous {
        .Some(value) => neotales.os.env.unsafe.unsafe_set_var("APP_MODE", value)?,
        .None => neotales.os.env.unsafe.unsafe_unset_var("APP_MODE")?,
    }
}
```

If the restore itself fails, the error propagates and the process environment may keep the temporary value. Keep this window at startup, with no threads running.

## What not to do

- Do not call `unsafe_set_var` from request handlers, worker threads, or after `dlopen`-style library loading that caches `getenv` results.
- Do not put secrets in the process environment to share with C libraries unless you accept that any child process inherits them. Prefer `Command.env(...)` for one child, or a keyring (`neotales.os.keyring`) for storage.
- Do not assume a previously spawned child sees a later mutation. Children inherit at spawn time.

## Wiring

`Sys` is a `shareable extern service`. Its methods are package-private; external callers use the three free functions. Wire it once at the root:

```blood
provide { neotales.os.env.unsafe.Sys } {
    neotales.os.env.unsafe.unsafe_set_var("APP_MODE", "prod")?
}
```

The package depends on `neotales.os.env` with the `.Env` capability and declares FFI symbols `blood_env_os_*` with C sources `c/env_os_unix.c` (Linux and macOS) and `c/env_os_win.c` (Windows).
