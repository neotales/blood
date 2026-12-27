# neotales.win.accounts

Creates and manages local Windows users, groups, and group membership.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/accounts --name neotales.win.accounts
```

Add `Dep { name: "neotales.win.accounts", allow_ffi: true }` to enable the native C shim.

## What you can do

**Create and list a local user.** Mutations on the live Windows layer require administrator access. 👥

```blood
fn create_account() -> Vec<neotales.win.accounts.LocalUser> needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    let spec = neotales.win.accounts.CreateUserSpec {
        name: "alice",
        password: "Correct-Horse-42",
        full_name: "Alice Example",
        comment: "test user",
        disabled: false,
    }
    neotales.win.accounts.AccountStore.create_user(spec)?
    neotales.win.accounts.AccountStore.list_users()?
}
```

Use `AccountStore.Memory` in tests. It never changes host accounts. Non-Windows live operations return `UnsupportedPlatform`.

## Licence

[MIT](../../../LICENSE.md)
