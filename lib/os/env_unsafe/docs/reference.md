# neotales.os.env.unsafe reference

Namespace: `neotales.os.env.unsafe`. Depends on `neotales.os.env` (capability `.Env`). FFI is required; declare `allow_ffi: true` on the dependency.

## Service

`pub shareable extern service Sys` - an opaque capability token wired at an authorized root with `provide { neotales.os.env.unsafe.Sys }`. It has no public methods; the free functions below are the API.

## Functions

| Function | Needs | Fails | Behaviour |
| --- | --- | --- | --- |
| `unsafe_get_var(key: str) -> Option<str>` | `Sys` | `neotales.os.env.EnvError` | Reads the live OS process environment (`getenv` / `GetEnvironmentVariableW`). `.Some` includes empty values; `.None` means absent. |
| `unsafe_set_var(key: str, value: str) -> ()` | `Sys` | `neotales.os.env.EnvError` | Sets or replaces the OS variable (`setenv` / `SetEnvironmentVariableW`). |
| `unsafe_unset_var(key: str) -> ()` | `Sys` | `neotales.os.env.EnvError` | Removes the OS variable (`unsetenv` / `SetEnvironmentVariableW` with null). Unsetting an absent key is not an error at the Blood layer. |

Validation happens in Blood before the FFI call: an empty key, a key containing `=` or NUL, and a value containing NUL fail with `EnvError`. OS failures surface as `EnvError` with a redacted description that never contains the key or value.

## Capability table

| Capability | Supported |
| --- | --- |
| Read one live OS variable | Yes, `unsafe_get_var` |
| Set or unset one live OS variable | Yes |
| Snapshot all OS variables atomically | No, use `neotales.os.env.process_environment_snapshot()` (pure package, `std.sys.Env`) |
| Thread-safe mutation | No, process-global C state; call at single-threaded startup only |
| Scoped or transactional mutation | No, save and restore manually (see recipes) |
| PATH editing helpers | No, use `neotales.os.env` `Environment` and `Platform` helpers, then apply values deliberately |
| Template expansion | No, use `neotales.os.env.expand` |

## Not supported here

- Listing or iterating the live environment through this package.
- Any guarantee about concurrent readers in other threads or C libraries.
- Restoring state on panic or failure. There is no RAII guard in this package.
