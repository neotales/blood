# neotales.os

Checks whether the current process has an elevated Unix user ID or Windows token.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/elevated --name neotales.os
```

This package uses FFI. Declare `Dep { name: "neotales.os", allow_ffi: true }`.

## What you can do

**Check the current process.** On Unix, elevated means effective UID 0. On Windows, it means the token's elevation flag is set. 🛡️

```blood
provide { neotales.os.Sys } {
    let elevated = neotales.os.is_elevated()?
    assert elevated == neotales.os.status()?.is_elevated()
}
```

**Mock the result.** Use `Elevation.Fixed` when the caller needs an injectable service.

```blood
provide { neotales.os.Elevation.Fixed(true) } {
    assert neotales.os.Elevation.is_elevated()?
}
```

The result describes this process's token or effective UID, not whether the user account is an administrator.

## Licence

[MIT](../../../LICENSE.md)
