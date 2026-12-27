# neotales.win.accounts

Creates, deletes, and enumerates Windows local users and groups and manages group membership through the NetApi32 account APIs.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/accounts --name neotales.win.accounts
```

Add `Dep { name: "neotales.win.accounts", allow_ffi: true }` to enable the native C shim. On Windows the shim links `netapi32`; elsewhere it links a stub.

## What you can do

**Create a local user and list accounts.** Mutations on the live Windows layer require an administrator token. Passwords are never returned by any read operation. 👥

```blood
provide { neotales.win.accounts.Sys, neotales.win.accounts.AccountStore.Live } {
    let spec = neotales.win.accounts.CreateUserSpec {
        name: "alice",
        password: "Correct-Horse-42",
        full_name: "Alice Example",
        comment: "test user",
        disabled: false,
    }
    neotales.win.accounts.AccountStore.create_user(spec)?
    let users = neotales.win.accounts.AccountStore.list_users()?
}
```

**Manage groups and membership.** `create_group`, `add_group_member`, and `list_group_members` cover the group lifecycle. Names match ASCII case-insensitively, like SAM. 🔎

```blood
pub fn grant() -> () needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    neotales.win.accounts.AccountStore.create_group("deployers", "deployment operators")?
    neotales.win.accounts.AccountStore.add_group_member("deployers", "alice")?
    let members = neotales.win.accounts.AccountStore.list_group_members("deployers")?
}
```

**Test on any platform with the memory layer.** `AccountStore.Memory` applies the same validation and error shapes and never touches host accounts. It wipes a deleted user password copy before dropping the record. 🧪

```blood
provide { neotales.win.accounts.AccountStore.Memory } {
    assert neotales.win.accounts.AccountStore.is_supported()
    assert neotales.win.accounts.AccountStore.list_users()?.len() == 0u64
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
