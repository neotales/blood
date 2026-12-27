# neotales.linux.users reference

The package wraps the Linux libc user and group database plus `shadow-utils` account commands. One C shim is guarded by `#ifdef __linux__`: on Linux it uses `<pwd.h>`, `<grp.h>`, and `<unistd.h>`; on macOS and Windows the stub branch returns `-ENOSYS`, so the package links everywhere and the live layer reports `Unsupported`.

## Interface

- Service `LinuxUsers` with layers `LinuxUsers.Live` (needs `Sys`, `std.sys.Process`, `std.sys.Fs`) and `LinuxUsers.Memory`, plus free helpers `is_available`, `current_uid`, `current_euid`, `current_gid`, `current_egid`, `lookup_user`, `lookup_user_by_uid`, `list_users`, `lookup_group`, `lookup_group_by_gid`, `list_groups`, `user_groups`, `create_user`, `delete_user`, `add_user_to_group`, `remove_user_from_group`, `create_group`, and `delete_group`.
- Parsers: `parse_passwd(text)` and `parse_group(text)`. Types: `PasswdEntry`, `GroupEntry`, `CreateUserOptions` (with `new` and `with_*` builders), and `CreateGroupOptions` (with `new`, `with_gid`, and `with_system`).
- Name checks: `validate_name`, `validate_lookup_name`, `is_valid_name`, `is_valid_username`, `is_valid_groupname`, and `is_valid_lookup_name`.

## Platform access

Pure Blood: both text parsers and all name validation. OS calls: `Live` does libc lookups (`getpwuid_r`, `getpwnam_r`, `getgrgid_r`, `getgrnam_r`, `getgrouplist`, `getuid` and friends) through the C shim, reads `/etc/passwd` and `/etc/group` for listings, and runs `useradd`, `usermod`, `userdel`, `groupadd`, and `groupdel` through `neotales.exec`.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| User and group lookups by name and id, listings, and current ids on Linux | Supported via `LinuxUsers.Live` |
| Create, delete, and membership management (needs root) | Supported via `useradd` and friends on `Live` |
| Parse `/etc/passwd` and `/etc/group` text | Supported (pure Blood) |
| Deterministic tests on macOS and Windows | Supported via `LinuxUsers.Memory` |
| Any live operation off Linux | Not supported; fails with `LinuxUserError.Unsupported` |
| Password setting for new users | Not supported by this package; `useradd` runs without a password argument here |

## Types and errors

- `LinuxUserError` variants: `Unsupported`, `NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidName`, `CommandFailed(i32)` (carrying the exit code, `-1` for could-not-start, `-124` for timeout), `Io`, and `Syscall(i32)` carrying the native status code. `LinuxUserError.describe(err)` returns a short message.
- `PasswdEntry` fields: `name`, `uid`, `gid`, `gecos`, `home_dir`, `shell`. `GroupEntry` fields: `name`, `gid`, `members` (supplementary members listed in the record; primary membership is not necessarily listed, see `user_groups`).

Names that are empty, start with `-`, or contain a colon, slash, whitespace, or a control character fail with `InvalidName` before any lookup or command runs. Account commands that exit non-zero fail with `CommandFailed(code)`.
