# neotales.os recipes

Package `neotales.os` lives in `lib/os/elevated`. H1 and install name are `neotales.os`, not `neotales.os.elevated`.

## Gate a destructive operation

```blood
pub fn refuse_unless_elevated() needs { neotales.os.Elevation } fails { neotales.os.ElevationError } {
    if !neotales.os.Elevation.is_elevated()? {
        return
    }
    assert neotales.os.Elevation.status()? == .Elevated
}
```

Prefer the checked `is_elevated()` or `status()` when a failed check should stop work. Use `is_elevated_or_false()` only when the documented fallback (answer `false` on failure) is the behaviour you want, for example when deciding whether to show an install hint: a failed check then reads as not elevated instead of crashing the hint.

## Wire the live check at the root

```blood
provide { neotales.os.Sys } {
    let status = neotales.os.status()?
    assert status.describe() == "elevated" || status.describe() == "standard"
}
```

`Sys` is a shareable extern service whose methods are package-private. External code cannot call the raw `blood_is_elevated_*` C entry points; it goes through `is_elevated()`, `status()`, `is_elevated_or_false()`, `effective_uid()`, or `real_uid()`, or through the `Elevation` service.

## Make tests deterministic

```blood
provide { neotales.os.Elevation.Fixed(false) } {
    assert neotales.os.Elevation.status()? == .Standard
    assert neotales.os.Elevation.effective_uid() == .None
}
provide { neotales.os.Elevation.Failing(neotales.os.ElevationError.SystemError(13)) } {
    assert !neotales.os.Elevation.is_elevated_or_false()
}
```

`Elevation.Fixed` always reports the fixed answer and `.None` uids. `Elevation.Failing` fails `is_elevated()` and `status()` with the given error, answers `false` from `is_elevated_or_false()`, and reports `.None` uids.

## Compare real and effective uid on Unix

```blood
provide { neotales.os.Sys } {
    let euid = neotales.os.effective_uid()
    let ruid = neotales.os.real_uid()
    assert euid == ruid || euid.is_some()
}
```

A setuid binary has euid 0 with a non-zero ruid. Elevation follows euid on Unix, which is why `is_elevated()` uses the effective check and not the real uid. On Windows both helpers return `.None`.

## Supported versus not yet supported

| Supported | Not supported |
| --- | --- |
| Elevated check (euid 0 on Unix, elevated token on Windows) | Elevating the current process |
| `ElevationStatus.Elevated` / `.Standard` with `is_elevated()` and `describe()` | Asking whether the user account is an administrator |
| Real and effective uid on Unix, `.None` on Windows | Numeric user ids on Windows |
| Injectable `Elevation.Fixed` and `Elevation.Failing` layers | Caching the answer across a token or uid change in the same process |
