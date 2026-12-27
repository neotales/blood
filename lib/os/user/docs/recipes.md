# neotales.os.user recipes

## Current user, login shell style

```blood
pub fn greet() -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let user = neotales.os.user.current()?
    "hello ${user.name} (${user.username}) home=${user.home_dir}"
}
```

`User` fields: `uid`, `gid`, `username`, `name`, `home_dir`. On Unix, `name` is the gecos display name up to the first comma. On Windows, `username` is `DOMAIN\name` when a domain is present, and `name` falls back to the account name when no display name is available.

## Resolve names for a provisioning step

```blood
pub fn plan(name: str) -> (str, Vec<str>) needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let user = neotales.os.user.lookup(name)?
    let groups = neotales.os.user.group_ids(user)?
    (user.home_dir.clone(), groups)
}
```

On Windows, `gid` may be empty for a non-current account returned by `lookup`. Do not assume a primary group id is always present there.

## Look up groups

```blood
pub fn group_name_for(user: str) -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let account = neotales.os.user.lookup(user)?
    neotales.os.user.lookup_group_id(account.gid)?.name
}
```

`lookup_group(name)` and `lookup_group_id(gid)` return `Group { gid, name }`. `lookup_id(uid)` is the by-id counterpart of `lookup(username)`.

## Test with a mock database

```blood
provide { neotales.os.user.UserDb.Mock(neotales.os.user.MockDb.new(neotales.os.user.User { uid: "1000", gid: "1000", username: "ada", name: "Ada", home_dir: "/home/ada" })) } {
    assert neotales.os.user.current()?.username == "ada"
}
```

Build richer fixtures with `MockDb.with_user`, `with_group`, and `with_group_ids(uid, gids)`. The mock layer needs no FFI and behaves the same on every platform, which makes it the right layer for unit tests of code that only consumes `UserDb`.

## Handle failures without leaking names into logs

`UserError.describe` never echoes the requested name or id. Log the description, and keep the payload (read it only at a destination authorised to receive caller data).

| Supported | Not supported |
| --- | --- |
| Current user, lookup by name and by id, group lookup by name and by id, group ids for a user | Creating, modifying, or deleting accounts or groups |
| Live native lookups plus a deterministic mock | Password or credential verification |
| Decimal ids on Unix, SID strings on Windows | Assuming `gid` is present for a non-current Windows account |
