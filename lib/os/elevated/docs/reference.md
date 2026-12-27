# neotales.os reference

Namespace: `neotales.os`. FFI: declare `Dep { name: "neotales.os", allow_ffi: true }`. C shims: `c/is_elevated_unix.c` (Linux, macOS) and `c/is_elevated_win.c` (Windows, links `advapi32`).

## Types

- `ElevationStatus`: `.Elevated`, `.Standard`. Methods: `is_elevated(status) -> bool`, `describe(status) -> str` (`"elevated"` or `"standard"`).
- `ElevationError`: `.TokenOpenFailed(i32)`, `.TokenQueryFailed(i32)`, `.SystemError(i32)`. The payload is an OS error code (a Win32 code on Windows). `ElevationError.describe(err)` renders a one-line description containing only that numeric code.

## Free functions (need `Sys`)

| Function | Returns | Fails |
| --- | --- | --- |
| `is_elevated()` | `bool` | `ElevationError` |
| `status()` | `ElevationStatus` | `ElevationError` |
| `is_elevated_or_false()` | `bool`, `false` on failure | Never |
| `effective_uid()` | `Option<u32>`, `.None` on Windows | Never |
| `real_uid()` | `Option<u32>`, `.None` on Windows | Never |

On Unix the check is `geteuid() == 0` and cannot fail. On Windows it opens the process token and queries `TokenElevation`; open and query failures map to `TokenOpenFailed` and `TokenQueryFailed`.

## Elevation service

`pub service Elevation default Elevation.Live` with methods `is_elevated()`, `status()`, `effective_uid()`, `real_uid()`, `is_elevated_or_false()`.

Layers:

- `Elevation.Live` (default): reads the host through `Sys`. Provide both at the root: `provide { neotales.os.Sys, neotales.os.Elevation.Live }`.
- `Elevation.Fixed(move elevated: bool)`: fixed answer, `.None` uids.
- `Elevation.Failing(move err: ElevationError)`: `is_elevated` and `status` fail with `err`; `is_elevated_or_false` answers `false`; uids are `.None`.

## Sys service

`pub shareable extern service Sys` with package-private methods wrapping `blood_is_elevated_check`, `blood_is_elevated_euid`, and `blood_is_elevated_uid`. The check returns one packed `i64` (status in the low 32 bits, OS error code in the high 32 bits), so no second FFI call and no thread-local error slot are involved.

## Not supported

- Elevating the process, checking group membership, or checking whether a different user is an administrator.
- Numeric uids on Windows.
