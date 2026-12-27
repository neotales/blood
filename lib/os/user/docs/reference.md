# neotales.os.user reference

Namespace: `neotales.os.user`. FFI: `Dep { name: "neotales.os.user", allow_ffi: true }`; C shims `c/os_user_unix.c` and `c/os_user_win.c` (Windows links `advapi32`, `secur32`, `userenv`).

## Types

- `User`: fields `uid: str`, `gid: str`, `username: str`, `name: str`, `home_dir: str`.
- `Group`: fields `gid: str`, `name: str`.
- `UserError`: `.UnknownUser(str)`, `.UnknownUserId(str)`, `.UnknownGroup(str)`, `.UnknownGroupId(str)`, `.SystemError(str)`, `.Unsupported`. `UserError.describe(err)` is redacted: names and ids never appear in the description.

On Unix, `uid` and `gid` are decimal strings. On Windows they are SID strings; `username` and group `name` are `DOMAIN\name` when a domain is present. A non-current Windows account from `lookup` may have an empty `gid`.

## UserDb service

`pub service UserDb default UserDb.Live`. Free helpers need `UserDb`:

| Helper | Returns | Fails |
| --- | --- | --- |
| `current()` | `User` | `UserError` |
| `lookup(username)` | `User` | `UserError` |
| `lookup_id(uid)` | `User` | `UserError` |
| `lookup_group(name)` | `Group` | `UserError` |
| `lookup_group_id(gid)` | `Group` | `UserError` |
| `group_ids(user)` | `Vec<str>` | `UserError` |

Layers: `UserDb.Live` (needs the native layer, reads the host account database) and `UserDb.Mock(move data: MockDb)`.

## MockDb

`MockDb.new(current_user)`, `with_user(data, user)`, `with_group(data, group)`, `with_group_ids(data, uid, gids)`. Builder methods take and return the mock by value where the source does; check signatures with `blood map --sig lib/os/user` before relying on mutability details.

## Not supported

- Writing accounts or groups, changing passwords, or verifying credentials.
- Numeric ids on Windows. Ids are strings on every platform by design.
