# neotales.win.accounts

Windows local user and group account management for Blood: create,
delete, and enumerate local users and groups and manage group
membership through `netapi32` (`NetUserAdd` / `NetUserDel` /
`NetUserEnum` / `NetLocalGroupAdd` / `NetLocalGroupDel` /
`NetLocalGroupEnum` / `NetLocalGroupAddMembers` /
`NetLocalGroupDelMembers` / `NetLocalGroupGetMembers` /
`NetApiBufferFree`), with a mockable service layer so the same code
runs and is tested deterministically on Linux, macOS, and Windows —
the memory layer never touches host accounts, in tests or anywhere.

| Platform | Behavior |
| --- | --- |
| Windows | Native local accounts via `c/win_acct_win.c` (linked against `netapi32`) |
| Linux / macOS | `c/win_acct_stub.c`: `is_supported()` is `false`, other native calls fail with `AccountError.UnsupportedPlatform` |

## Install

This package lives at `lib/win/accounts` in the `neotales/blood`
workspace (`package.blood` declares `neotales.win.accounts` 0.1.0).
Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/accounts
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.win.accounts", allow_ffi: true }
```

All symbols live in the `neotales.win.accounts` namespace. Examples below are
written as a consumer in another namespace would write them.

## Wiring a store

Operations go through the `AccountStore` service. Provide one layer at
the root (typically `main` or a test):

```blood
// Native Windows local accounts. On Linux/macOS this layer reports
// UnsupportedPlatform instead of touching any account. On Windows it
// needs an administrator token for mutations.
provide { neotales.win.accounts.Sys, neotales.win.accounts.AccountStore.Live } { ... }

// Deterministic in-memory store: identical validation and error
// shapes. Use it in tests and on any platform; it never mutates the
// host machine.
provide { neotales.win.accounts.AccountStore.Memory } { ... }
```

The `Memory` layer keeps passwords only inside its private state;
no operation ever returns one. Names match ASCII case-insensitively
with first-stored casing preserved, like SAM account names. Deleting
a user also drops its group memberships.

> **Handle with care.** The native layer creates and deletes real
> local accounts and changes group membership. That normally needs an
> administrator token, and mistakes are destructive (deleting a user
> removes its profile access). Never point `Live` at a machine in CI
> tests — use `AccountStore.Memory`.

## Examples

### 1. Create a user and list users

`create_user` takes a `CreateUserSpec`; `list_users` returns
password-free `LocalUser` rows (name, full name, comment, disabled).

```blood
pub fn provision() -> () needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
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

### 2. Groups and memberships

`create_group(name, comment)`, `add_group_member(group, member)`,
`remove_group_member`, and `list_group_members(group) -> Vec<str>` —
member names only, never passwords or SIDs.

```blood
pub fn team() -> () needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    neotales.win.accounts.AccountStore.create_group("devs", "developers")?
    neotales.win.accounts.AccountStore.add_group_member("devs", "alice")?
    let members = neotales.win.accounts.AccountStore.list_group_members("devs")?
}
```

### 3. Delete users and groups

`delete_user` and `delete_group` fail with `NotFound` when the
account does not exist (so does removing a non-member, and listing
members of a missing group).

```blood
pub fn deprovision() -> () needs { neotales.win.accounts.AccountStore } fails { neotales.win.accounts.AccountError } {
    neotales.win.accounts.AccountStore.remove_group_member("devs", "alice")?
    neotales.win.accounts.AccountStore.delete_group("devs")?
    neotales.win.accounts.AccountStore.delete_user("alice")?
}
```

### 4. Talk to the native surface directly

`neotales.win.accounts.is_supported`, `list_users`, `create_user`,
`delete_user`, `list_groups`, `create_group`, `delete_group`,
`add_group_member`, `remove_group_member`, and `list_group_members`
are the native operations behind `Live`; they need
`neotales.win.accounts.Sys` provided. Most callers should prefer the
`AccountStore` service.

```blood
pub fn probe() -> bool needs { neotales.win.accounts.Sys } {
    neotales.win.accounts.is_supported()
}
```

## Errors and password hygiene

Every failure is an `AccountError` (`UnsupportedPlatform`,
`AlreadyExists`, `NotFound`, `AccessDenied`, `InvalidName`,
`PasswordPolicy`, `SystemError(i32)`). Errors never contain account
names or passwords — `SystemError` carries only the numeric
Win32/NetApi code — so an error value is safe to log.
`AccountError.describe()` renders a short, password-free message.

Validation happens before any native call on every layer: empty
names, NUL bytes, and names containing characters Windows forbids in
SAM account names (`" / \ [ ] : ; | = , + * ? < > @` and control
characters) are `InvalidName`; an empty password is `PasswordPolicy`.
The machine's full password policy (length, complexity, history) is
enforced by the OS on the `Live` layer and surfaces as
`PasswordPolicy` there too.

Passwords cross the FFI boundary only as the `password` argument of
`create_user`. The native shim wipes its wide-character copy before
freeing it, and no read operation (`list_users`, group listings)
returns password material of any kind.

## Testing

```sh
blood test lib/win/accounts
blood check
blood lint lib/win/accounts
```

The suite exercises `AccountStore.Memory` end to end (create/list
users, duplicate detection, validation, delete, groups and
memberships, layer isolation) and asserts that the native surface and
`Live` layer report `UnsupportedPlatform` off Windows. On Windows the
native tests only probe `is_supported()` and enumerate users, so the
suite never mutates host accounts in CI.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `AccountError` | enum | `UnsupportedPlatform`, `AlreadyExists`, `NotFound`, `AccessDenied`, `InvalidName`, `PasswordPolicy`, `SystemError(i32)`; `describe()` never echoes passwords |
| `LocalUser` | struct | `name`, `full_name`, `comment`, `disabled` (never a password) |
| `LocalGroup` | struct | `name`, `comment` |
| `CreateUserSpec` | struct | `name`, `password`, `full_name`, `comment`, `disabled` |
| `AccountStore` | service | `is_supported`, `list_users`, `create_user`, `delete_user`, `list_groups`, `create_group`, `delete_group`, `add_group_member`, `remove_group_member`, `list_group_members` |
| `AccountStore.Live` | layer | Native store; needs `Sys` provided alongside |
| `AccountStore.Memory` | layer | Deterministic in-memory store (tests; never touches the host) |
| `is_supported` / `list_users` / `create_user` / … | native fns | Direct `Sys` surface behind `Live` |
| `Sys` | extern service | The `blood_win_acct_*` C entry points; provide at an authorized root |
