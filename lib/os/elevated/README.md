# neotales.os

Whether the current process runs with administrative rights — a
Blood port of the `is-elevated` check — for Linux, macOS, and
Windows:

- **Unix** (Linux and macOS, `c/is_elevated_unix.c`): elevated when
  `geteuid() == 0` (the process's effective user id is root).
  `effective_uid()` / `real_uid()` return `geteuid()` / `getuid()`.
- **Windows** (`c/is_elevated_win.c`, linked against `advapi32`):
  `OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, …)` +
  `GetTokenInformation(…, TokenElevation, …)` + `CloseHandle(…)`:
  elevated when `TokenIsElevated != 0`. Windows has no numeric user
  ids, so `effective_uid()` / `real_uid()` return `.None` there.

The native calls sit behind the `Sys` extern service, and the same
operations are exposed twice: as free helpers that need `Sys`
directly, and through the mockable
[`Elevation`](#the-elevation-service) service (`Elevation.Live` for
the host, `Elevation.Fixed(elevated)` for deterministic tests).

> Elevation is a statement about this process's token / effective
> uid, not a general authorisation decision: on Windows a standard
> user can hold an unelevated filtered token while being a member of
> Administrators, and on Unix a setuid-root binary is "elevated"
> only while it runs with euid 0. Check it to decide whether *this*
> process already has the rights it needs, not who the user is.

## Install

This package lives at `lib/os/elevated` in the `neotales/blood`
workspace (`package.blood` declares `neotales.os` 0.1.0). Consume it
from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/os/elevated
```

It uses FFI, so an external consumer needs
`Dep { name: "neotales.os", allow_ffi: true }`. All symbols live in
the `neotales.os` namespace (note the doubled name in
`neotales.os.is_elevated()` below). Wire the native surface at an
authorized root:

```blood
provide { neotales.os.Sys } {
    // neotales.os.is_elevated()?
}
```

## Types

```blood
@derive(Copy, Eq)
pub enum ElevationStatus {
    Elevated,
    Standard,
}

@derive(Copy, Eq)
pub enum ElevationError {
    TokenOpenFailed(i32),   // OpenProcessToken failed (Windows)
    TokenQueryFailed(i32),  // GetTokenInformation(TokenElevation) failed (Windows)
    SystemError(i32),       // any other OS failure
}
```

The `i32` payload is the operating-system error code reported by
the failed call (a Win32 error on Windows) — a number, never caller
input. `ElevationError.describe(err)` renders a redacted one-liner
such as `"failed to open process token (error 5)"`;
`ElevationStatus.describe(status)` is `"elevated"` / `"standard"`,
and `ElevationStatus.is_elevated(status)` folds a status back to a
`bool`.

## Examples

These snippets are the same shapes the test suite runs
(`src/is_elevated_tests.blood`); tests infer their `fails` row, so
`?` works directly inside a test block.

### 1. The live check, through `Sys`

`is_elevated()` is euid 0 on Unix and the token's `TokenElevation`
flag on Windows. `status()` is the same answer as an
`ElevationStatus`.

```blood
pub fn privilege() -> str needs { neotales.os.Sys } fails { neotales.os.ElevationError } {
    let status = neotales.os.status()?
    "this process is ${status.describe()}"
}

test "live privilege" {
    provide { neotales.os.Sys } {
        let elevated = neotales.os.is_elevated()?
        assert neotales.os.status()?.is_elevated() == elevated
        assert privilege()? == if elevated { "this process is elevated" } else { "this process is standard" }
    }
}
```

### 2. User ids on Unix, `.None` on Windows

`effective_uid()` is `geteuid()` and `real_uid()` is `getuid()` on
Linux/macOS — `effective_uid()` always agrees with
`std.os.current_euid()` there. On Windows both are `.None`, so code
cannot mistake "no user id" for root (`uid 0`). Elevation is judged
by the *effective* id, so `is_elevated()` is exactly
`effective_uid() == .Some(0)` on Unix.

```blood
test "uids" {
    provide { neotales.os.Sys } {
        if std.os.target() is .Windows {
            assert neotales.os.effective_uid() == .None
            assert neotales.os.real_uid() == .None
        } else {
            assert neotales.os.effective_uid() == std.os.current_euid()
            match neotales.os.effective_uid() {
                .Some(euid) => assert neotales.os.is_elevated()? == (euid == 0u32),
                .None => assert false,
            }
        }
    }
}
```

### 3. The conservative helper

`is_elevated_or_false()` answers `false` when the check itself
fails (for example, the Windows token cannot be opened) instead of
propagating the error — the safe answer for a guard that proceeds
only when elevation is *known* absent. Prefer `is_elevated()` when
the failure reason matters.

```blood
pub fn may_restart_unelevated() -> bool needs { neotales.os.Sys } {
    !neotales.os.is_elevated_or_false()
}

test "or-false helper agrees on the host" {
    provide { neotales.os.Sys } {
        assert neotales.os.is_elevated_or_false() == neotales.os.is_elevated()?
    }
}
```

### 4. Handle a failed check

On Windows the token calls can fail; the error carries the Win32
code and `describe()` never echoes token data or paths.

```blood
pub fn describe_elevation() -> str needs { neotales.os.Sys } {
    try { if neotales.os.is_elevated()? { "elevated" } else { "standard" } } catch {
        neotales.os.ElevationError.TokenOpenFailed(_) => "could not open the process token",
        neotales.os.ElevationError.TokenQueryFailed(_) => "could not query the process token",
        neotales.os.ElevationError.SystemError(code) => neotales.os.ElevationError.SystemError(code).describe(),
    }
}

test "describe the host" {
    provide { neotales.os.Sys } {
        let text = describe_elevation()
        assert text == "elevated" || text == "standard" || text.starts_with("could not") || text.starts_with("elevation check")
    }
}
```

### 5. Test both paths deterministically with `Elevation.Fixed`

Code that depends on the [`Elevation`](#the-elevation-service)
service never touches the host in tests: `Elevation.Fixed(true)` /
`Elevation.Fixed(false)` answer from the given boolean on every OS,
with no `Sys` wiring at all.

```blood
pub fn needs_elevation() -> str needs { neotales.os.Elevation } fails { neotales.os.ElevationError } {
    if neotales.os.Elevation.is_elevated()? {
        "proceed"
    } else {
        "ask for elevation"
    }
}

test "elevated path" {
    provide { neotales.os.Elevation.Fixed(true) } {
        assert needs_elevation()? == "proceed"
        assert neotales.os.Elevation.status()? == .Elevated
        assert neotales.os.Elevation.effective_uid() == .None
    }
}

test "standard path" {
    provide { neotales.os.Elevation.Fixed(false) } {
        assert needs_elevation()? == "ask for elevation"
        assert neotales.os.Elevation.status()? == .Standard
        assert !neotales.os.Elevation.is_elevated_or_false()
    }
}
```

### 6. The live service

`Elevation.Live` forwards every operation to the host check and
needs `Sys` wired alongside it at the root.

```blood
test "live service" {
    provide { neotales.os.Sys, neotales.os.Elevation.Live } {
        assert neotales.os.Elevation.is_elevated()? == neotales.os.is_elevated()?
        assert neotales.os.Elevation.effective_uid() == neotales.os.effective_uid()
    }
}
```

## The `Elevation` service

| Operation | Live (`Elevation.Live`, needs `Sys`) | Fixed (`Elevation.Fixed(elevated)`) |
|---|---|---|
| `is_elevated() -> bool` | host check, fails `{ ElevationError }` | the given bool |
| `status() -> ElevationStatus` | host check, fails `{ ElevationError }` | `.Elevated` / `.Standard` from the bool |
| `effective_uid() -> Option<u32>` | `geteuid()` on Unix, `.None` on Windows | `.None` |
| `real_uid() -> Option<u32>` | `getuid()` on Unix, `.None` on Windows | `.None` |
| `is_elevated_or_false() -> bool` | host check, `false` on failure | the given bool |

Every operation is also a free helper in the `neotales.os`
namespace (`neotales.os.is_elevated()`, `neotales.os.status()`, …)
that needs `Sys` directly. Depend on `Elevation` when the answer
must be mockable; depend on `Sys` (via the free helpers) for a
one-off check in a root.

Wire the live service explicitly in tests and other roots:

```blood
provide { neotales.os.Sys, neotales.os.Elevation.Live } {
    // Elevation ops now read the host OS.
}
```

## Native shims

Both shims export the same `blood_is_elevated_*` symbols (declared
as a trailing-`*` glob in `package.blood`'s `ffi.symbols`):

| Symbol | Unix | Windows |
|---|---|---|
| `blood_is_elevated_check() -> i32` | `1` if `geteuid() == 0`, else `0` | `1`/`0` from `TokenElevation`; `-1` token-open failed, `-2` token-query failed, `-3` other, each capturing the Win32 code |
| `blood_is_elevated_euid() -> i64` | `geteuid()` | `-1` (unsupported) |
| `blood_is_elevated_uid() -> i64` | `getuid()` | `-1` (unsupported) |
| `blood_is_elevated_error_code() -> i32` | `0` | thread-local Win32 code from the last failing check, `0` after success |

`Sys` is a `shareable extern service`: `geteuid`/`getuid` and the
token calls are thread-safe, and the Windows shim opens and closes
its own token handle per call, so concurrent checks need no lock.

## API overview

- **Types**: `ElevationStatus` (`Elevated`, `Standard`;
  `@derive(Copy, Eq)`; `is_elevated()`, `describe()`),
  `ElevationError` (`TokenOpenFailed(i32)`, `TokenQueryFailed(i32)`,
  `SystemError(i32)`; `@derive(Copy, Eq)`; `describe()`).
- **Free helpers** (all `needs { Sys }`): `is_elevated() -> bool`
  and `status() -> ElevationStatus`, both
  `fails { ElevationError }`; `effective_uid() -> Option<u32>`,
  `real_uid() -> Option<u32>`, `is_elevated_or_false() -> bool`,
  none of which fail.
- **Service** `Elevation` with layers `Elevation.Live`
  (`needs { Sys }`) and `Elevation.Fixed(move elevated: bool)`.
- **Native surface** `Sys` (`pub shareable extern service`): the
  four `blood_is_elevated_*` entry points above. Prefer the free
  helpers or `Elevation` unless you need the raw codes.

## Security notes

- The check is read-only and reveals nothing beyond elevated /
  standard (and, on Unix, your own uids). Error payloads are numeric
  OS codes only; `describe()` output is safe to log.
- Do not treat "elevated" as proof of a particular user or as an
  authorisation decision (see the note at the top). In particular,
  on Windows `TokenIsElevated` describes the *token*, so a filtered
  (unelevated) token of an administrator reads as `Standard` —
  correct for "does this process already have the rights?", wrong
  for "is this user an administrator?" (that is a group-membership
  question).
- `is_elevated_or_false()` deliberately collapses failure to
  `false`: use it only where treating "unknown" as "not elevated"
  is the safe direction for your guard.

## Test

```sh
blood test lib/os/elevated
blood check lib/os/elevated
blood lint lib/os/elevated
```

The suite runs the live check against the host OS (free helpers and
`Elevation.Live` agreeing, `effective_uid()` matching
`std.os.current_euid()` on Unix and `.None` on Windows,
status/elevation consistency) plus fully deterministic
`Elevation.Fixed(true)` / `Elevation.Fixed(false)` cases and the
`describe()` strings.

## Licence

MIT — see the repository `LICENSE.md`.
