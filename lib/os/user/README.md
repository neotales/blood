# neotales.os.user

Looks up users and groups through native operating-system account databases, with a mockable service for tests.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/user --name neotales.os.user
```

Add `Dep { name: "neotales.os.user", allow_ffi: true }` to enable the native C shims (`c/os_user_unix.c`, `c/os_user_win.c`).

## What you can do

**Read the current account.** 👤

```blood
fn whoami() -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let user = neotales.os.user.current()?
    user.username
}
```

**Look up by name or id, users and groups alike.** 🔎

```blood
fn home_of(name: str) -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    neotales.os.user.lookup(name)?.home_dir
}
```

**Replace host lookups in tests.** 🧪 `UserDb.Mock` takes a `MockDb` built with `MockDb.new(current_user)`, `with_user`, `with_group`, and `with_group_ids`. See [recipes](docs/recipes.md) and [reference](docs/reference.md).

This package reads account data. It does not create, modify, or delete accounts. UIDs and GIDs are decimal strings on Unix and SID strings on Windows.

## Licence

[MIT](../../../LICENSE.md)
