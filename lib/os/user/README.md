# neotales.os.user

Looks up users and groups through native operating-system account databases.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/user --name neotales.os.user
```

Add `Dep { name: "neotales.os.user", allow_ffi: true }` to enable the native C shims.

## What you can do

**Read the current process account.** `UserDb` allows tests to replace host lookups with a mock. 👤

```blood
fn whoami() -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let user = neotales.os.user.current()?
    user.username
}
```

The package reads account data. It does not create, modify, or delete accounts. UID and GID values are decimal strings on Unix and SID strings on Windows.

## Licence

[MIT](../../../LICENSE.md)
