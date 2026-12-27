# neotales.os

Checks whether the current process is elevated: effective uid 0 on Unix, or an elevated token on Windows.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/elevated --name neotales.os
```

This package uses FFI. Declare `Dep { name: "neotales.os", allow_ffi: true }`.

## What you can do

**Check the current process.** 🛡️ On Unix, elevated means effective UID 0. On Windows, it means the token elevation flag is set.

```blood
provide { neotales.os.Sys } {
    let elevated = neotales.os.is_elevated()?
    assert elevated == neotales.os.status()?.is_elevated()
}
```

**Mock the answer in tests.** 🧪 Use the `Elevation` service layers so tests do not depend on who runs them.

```blood
provide { neotales.os.Elevation.Fixed(true) } {
    assert neotales.os.Elevation.is_elevated()?
}
provide { neotales.os.Elevation.Failing(neotales.os.ElevationError.TokenOpenFailed(5)) } {
    assert !neotales.os.Elevation.is_elevated_or_false()
}
```

**Read the uids when you need them.** Unix builds report `effective_uid()` and `real_uid()`; Windows reports `.None` because it has no numeric user ids. Details in [recipes](docs/recipes.md) and [reference](docs/reference.md).

The result describes this process token or effective UID. It does not say whether the user account is an administrator, and it does not elevate anything.

## Licence

[MIT](../../../LICENSE.md)
