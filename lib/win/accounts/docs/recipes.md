# neotales.win.accounts recipes

Provide `neotales.win.accounts.Sys` plus either `AccountStore.Live` (native `netapi32`) or `AccountStore.Memory` (tests on any platform) at an authorized root. On Linux and macOS every live operation except `is_supported` fails with `AccountError.UnsupportedPlatform`.

## Create a local user

Build a `CreateUserSpec` with `name`, `password`, `full_name`, `comment`, and `disabled`. An empty password fails with `PasswordPolicy` before any native call on the memory layer. The `std.Show` output redacts the password, showing only its length.

```blood
pub fn make_user() -> () needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    let spec = neotales.win.accounts.CreateUserSpec {
        name: "bob",
        password: "Bob-Pass-987",
        full_name: "",
        comment: "",
        disabled: true,
    }
    neotales.win.accounts.AccountStore.create_user(spec)?
}
```

## List users and groups

`LocalUser` carries `name`, `full_name`, `comment`, and `disabled`, never the password. `LocalGroup` carries `name` and `comment`.

```blood
pub fn inventory() -> Vec<neotales.win.accounts.LocalUser> needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    neotales.win.accounts.AccountStore.list_users()?
}
```

## Delete a user or group

Both fail with `NotFound` when the name is missing. Deleting a user also removes it from every remembered group on the memory layer.

```blood
pub fn retire() -> () needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    neotales.win.accounts.AccountStore.delete_user("bob")?
    neotales.win.accounts.AccountStore.delete_group("deployers")?
}
```

## Add and remove group members

Adding fails with `AlreadyExists` when the user is already a member. Removing fails with `NotFound` when the group or membership is missing. The memory layer accepts `DOMAIN\name` members and stores the user first-stored casing.

```blood
pub fn membership() -> Vec<str> needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    neotales.win.accounts.AccountStore.add_group_member("deployers", "alice")?
    neotales.win.accounts.AccountStore.list_group_members("deployers")?
}
```

## Call the native surface directly

The free functions (`list_users`, `create_user`, `create_group`, `delete_user`, `delete_group`, `add_group_member`, `remove_group_member`, `list_group_members`, `list_groups`, `is_supported`) talk to `Sys` directly. Prefer the service methods so one call site works over either layer.

```blood
pub fn native() -> bool needs { neotales.win.accounts.Sys } {
    neotales.win.accounts.is_supported()
}
```
