# neotales.win.accounts reference

The package manages Windows local (SAM) accounts. On Windows the C shim links `netapi32` and calls `NetUserAdd`, `NetUserDel`, `NetUserEnum`, and the `NetLocalGroup*` functions; on Linux and macOS a stub links instead and reports `AccountError.UnsupportedPlatform`.

## Interface

- Service `AccountStore` with layers `AccountStore.Live` (needs `Sys`) and `AccountStore.Memory`, and methods `is_supported`, `list_users`, `create_user(spec)`, `delete_user(name)`, `list_groups`, `create_group(name, comment)`, `delete_group(name)`, `add_group_member(group, member)`, `remove_group_member(group, member)`, and `list_group_members(group)`.
- Native free functions over `Sys`: `list_users`, `create_user(spec)`, `delete_user(name)`, `list_groups`, `create_group(name, comment)`, `delete_group(name)`, `add_group_member(group, member)`, `remove_group_member(group, member)`, `list_group_members(group)`, and `is_supported()`.
- Types: `LocalUser` (`name`, `full_name`, `comment`, `disabled`), `LocalGroup` (`name`, `comment`), and `CreateUserSpec` (`name`, `password`, `full_name`, `comment`, `disabled`).

## Platform access

Pure Blood: name and password validation, case-insensitive SAM name matching, and the memory layer. OS calls: `Live` forwards every operation to the `netapi32` shim. On `Live` the shim wipes its wide-character password copy on every exit path; the caller `str` copy remains the caller responsibility.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Local user create, delete, and enumerate on Windows | Supported via `AccountStore.Live` (admin token required) |
| Local group create, delete, membership, and member listing on Windows | Supported via `AccountStore.Live` |
| Deterministic tests on Linux and macOS | Supported via `AccountStore.Memory` |
| Account operations off Windows | Not supported; fails with `AccountError.UnsupportedPlatform` |
| Reading back passwords | Not supported; no read operation returns a password |
| Domain accounts | Not supported; this package is local SAM accounts only |

## Types and errors

- `AccountError` variants: `UnsupportedPlatform`, `AlreadyExists`, `NotFound`, `AccessDenied`, `InvalidName`, `PasswordPolicy`, and `SystemError(i32)` carrying the raw Win32 or NetApi code as a positive magnitude (`SystemError(-1)` marks a local packed-buffer failure; a code whose magnitude does not fit `i32` saturates). Errors never echo account names or passwords, so they are safe to log. `describe` returns a short message.
- Names are rejected (`InvalidName`) when empty, `.` or `..`, whitespace-padded, over 256 bytes, or containing NUL, DEL, control characters, or SAM-forbidden characters; a NUL in password, full name, or comment also fails with `InvalidName`.

A password that fails machine policy (including empty where one is required) fails with `PasswordPolicy`. Duplicate names and duplicate memberships fail with `AlreadyExists`.
