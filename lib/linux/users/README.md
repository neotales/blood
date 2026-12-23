# neotales.linux.users

Linux user/group database lookup and account management for Blood:
libc lookups (`getuid`/`geteuid`/`getgid`/`getegid`,
`getpwuid_r`/`getpwnam_r`, `getgrgid_r`/`getgrnam_r`,
`getgrouplist`), pure `/etc/passwd` + `/etc/group` parsers, and
`useradd`/`usermod`/`userdel`/`groupadd`/`groupdel` wrappers —
behind a mockable service so the same code runs and is tested
deterministically on Linux, macOS, and Windows.

| Platform | Behavior |
| --- | --- |
| Linux | Native via `c/linux_users.c` (`#ifdef __linux__` branch over `<pwd.h>`/`<grp.h>`/`<unistd.h>`), `/etc/passwd`/`/etc/group` listings, account commands |
| macOS / Windows | Same C file's stub branch: lookups return `-ENOSYS`, id getters `-1`; every `Live` operation fails with `LinuxUserError.Unsupported`. `Memory` works everywhere |

## How this differs from `neotales.os.user`

`neotales.os.user` is the cross-platform, read-only, Go-`os/user`-style
API: it *looks up* accounts on Linux, macOS, and Windows, with
decimal-or-SID string ids, and never modifies anything.

`neotales.linux.users` (this package) is Linux-only and
*manage-capable*: numeric `u32` ids, full `PasswdEntry`/`GroupEntry`
records (gecos, shell, group members), `list_users`/`list_groups`,
`user_groups` by `getgrouplist`, and create/delete/membership
operations. Use `os.user` when you only need "who is the current
user / who is uid X" portably; use this package for Linux account
administration and for the richer records.

## Install

This package lives at `lib/linux/users` in the `neotales/blood`
workspace (`package.blood` declares `neotales.linux.users` 0.1.0,
depending on `neotales.exec`). Consume it from another Blood project
with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/linux/users
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.linux.users", allow_ffi: true }
```

All symbols live in the `neotales.linux.users` namespace. Examples
below are written as a consumer in another namespace would write
them.

## Wiring a database

Operations go through the `LinuxUsers` service. Provide one layer
at the root (typically `main` or a test):

```blood
// Native Linux database. On macOS/Windows every operation fails
// with Unsupported. Mutations need root on Linux.
provide { std.sys.Host, neotales.linux.users.Sys, neotales.linux.users.LinuxUsers.Live } { ... }

// Deterministic in-memory mock: identical validation and error
// shapes. Use it in tests and on any platform; it never touches
// host accounts, /etc/passwd, or any command.
provide { neotales.linux.users.LinuxUsers.Memory } { ... }
```

> **Handle with care.** The live layer creates and deletes real
> accounts and changes group membership (`useradd` and friends
> normally need root). Never point `Live` mutations at CI tests —
> the test suite only reads through `Live`; mutations are exercised
> against `Memory`.

## Examples

### 1. Current ids and root lookups (Live, read-only)

```blood
pub fn whoami() -> str needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    let root = neotales.linux.users.LinuxUsers.lookup_user_by_uid(0)?
    let uid = neotales.linux.users.LinuxUsers.current_uid()?
    "uid ${uid}; uid 0 is ${root.name} (${root.shell})"
}

test "live root" {
    provide { std.sys.Host, neotales.linux.users.Sys, neotales.linux.users.LinuxUsers.Live } {
        if std.os.linux() {
            assert neotales.linux.users.LinuxUsers.lookup_user("root")?.uid == 0u32
            assert neotales.linux.users.LinuxUsers.lookup_group_by_gid(0)?.name == "root"
            assert neotales.linux.users.LinuxUsers.list_users()?.len() > 0u64
            assert neotales.linux.users.LinuxUsers.user_groups("root")?.contains(0u32)
        }
    }
}
```

### 2. Parse `/etc/passwd` and `/etc/group` text (pure)

`parse_passwd`/`parse_group` are pure and total: blank lines,
`#` comments, and malformed lines are skipped.

```blood
test "parse" {
    let users = neotales.linux.users.parse_passwd("ada:x:1000:1000:Ada:/home/ada:/bin/bash\n")
    assert users[0].name == "ada"
    assert users[0].uid == 1000u32
    let groups = neotales.linux.users.parse_group("devs:x:2000:ada,bob\n")
    assert groups[0].members == ["ada", "bob"]
}
```

### 3. Create a user and manage groups (Memory in tests)

```blood
test "lifecycle" {
    provide { neotales.linux.users.LinuxUsers.Memory } {
        neotales.linux.users.LinuxUsers.create_group(
            neotales.linux.users.CreateGroupOptions.new("devs").with_gid(2000u32))?
        let ada = neotales.linux.users.LinuxUsers.create_user(
            neotales.linux.users.CreateUserOptions.new("ada").with_create_home(true).with_group("devs"))?
        assert ada.uid == 1000u32
        assert neotales.linux.users.LinuxUsers.user_groups("ada")? == [1000u32, 2000u32]
        neotales.linux.users.LinuxUsers.remove_user_from_group("ada", "devs")?
        neotales.linux.users.LinuxUsers.delete_user("ada", false)?
    }
}
```

On `Live` the same calls run `groupadd`/`useradd` (with `-m` when
`create_home`, `-r` when `system`, `--uid`/`--gid`/`--home-dir`/
`--shell`/`--comment`/`--groups` when set) and return the fresh
passwd entry looked up after the command succeeds. Membership is
`usermod --append --groups` / `usermod --remove --groups`; deletion
is `userdel [--remove]` / `groupdel`.

### 4. Validate names before they reach a command

Usernames and group names share one strict POSIX-style validator:
1–32 bytes, first byte a letter or `_`, then letters, digits, `_`,
`-`, `.`. That rejects empty names, colons, slashes, whitespace,
control characters, a leading `-`, and other punctuation.

```blood
test "names" {
    assert neotales.linux.users.is_valid_name("ada_1")
    assert !neotales.linux.users.is_valid_name("-bad")
    assert !neotales.linux.users.is_valid_name("bad/name")
}
```

## Errors and safety

Every failure is a `LinuxUserError` (`Unsupported`, `NotFound`,
`AlreadyExists`, `PermissionDenied`, `InvalidName`,
`CommandFailed(i32)`, `Io`, `Syscall(i32)`). Errors never echo
account names, paths, or command output — only numeric codes — so
an error value is safe to log; `describe()` renders a redacted
one-liner.

- Validation runs before any lookup or command on every layer.
  Home/shell fields must be absolute paths; comment (GECOS) fields
  must not contain NUL, colon, or control characters.
- Commands are built as argv vectors through `neotales.exec` —
  there is no shell anywhere in the chain, and validated names
  cannot be mistaken for options.
- `list_users`/`list_groups` read `/etc/passwd` and `/etc/group`
  only. Single lookups go through libc/NSS, so an NSS-only account
  (LDAP, SSSD) can be found by lookup yet absent from a listing.
- `user_groups` is `getgrouplist` on `Live` (primary group
  included); on `Memory` it is the primary gid plus each group
  whose member list names the user.
- Account data identifies people (usernames, home directories,
  shells). Treat entries as personal data; do not log them
  wholesale.

## The `Memory` layer

`LinuxUsers.Memory` keeps users and groups in a mutex-guarded
in-memory state — creation order preserved, names matched exactly
(Linux names are case-sensitive), deleting a user drops its
memberships, and `remove_home` is accepted and ignored (there are
no files). Missing ids allocate from 100 (system) or 1000,
primary gid defaults to the uid, home to `/home/<name>`
(`/nonexistent` for system users), shell to `/bin/bash`
(`/usr/sbin/nologin` for system users). Current ids are `1000`.
It is a test/development double — it never touches the host.

## Testing

```sh
blood test lib/linux/users
blood check
blood lint lib/linux/users
```

The suite covers name validation, both parsers, the full `Memory`
CRUD lifecycle (create/duplicate/lookup/list/membership/delete,
isolation between scopes), and a Linux-gated live test exercising
real libc `current_uid()`/`lookup_user_by_uid(0)` /
`lookup_user("root")` / `lookup_group_by_gid(0)` / listings /
`user_groups("root")`. Live mutations are never run in CI; off
Linux the suite asserts `Unsupported` instead.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `PasswdEntry` | struct | `name`, `uid: u32`, `gid: u32`, `gecos`, `home_dir`, `shell` |
| `GroupEntry` | struct | `name`, `gid: u32`, `members: Vec<str>` |
| `CreateUserOptions` | struct | `new(name)` plus chainable `move` builders `with_uid`, `with_gid`, `with_home_dir`, `with_shell`, `with_comment`, `with_create_home`, `with_system`, `with_groups`, `with_group`; fields `name`, `uid`, `gid`, `home_dir`, `shell`, `comment`, `create_home`, `system`, `groups` |
| `CreateGroupOptions` | struct | `new(name)` plus `with_gid`, `with_system`; fields `name`, `gid`, `system` |
| `LinuxUserError` | enum | `Unsupported`, `NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidName`, `CommandFailed(i32)`, `Io`, `Syscall(i32)`; `describe()` never echoes names |
| `is_valid_name` / `validate_name` | fns | Strict POSIX-style account-name rules (aliases `is_valid_username`, `is_valid_groupname`) |
| `parse_passwd` / `parse_group` | fns | Pure `/etc/passwd` / `/etc/group` parsers; malformed lines skipped |
| `LinuxUsers` | service | `is_available`, `current_uid/euid/gid/egid`, `lookup_user`, `lookup_user_by_uid`, `list_users`, `lookup_group`, `lookup_group_by_gid`, `list_groups`, `user_groups`, `create_user`, `delete_user`, `add_user_to_group`, `remove_user_from_group`, `create_group`, `delete_group` |
| `LinuxUsers.Live` | layer | libc + `/etc` files + `neotales.exec` commands; needs `Sys` and `std.sys.Host`; `Unsupported` off Linux |
| `LinuxUsers.Memory` | layer | Deterministic in-memory mock (tests; never touches the host) |
| `Sys` | extern service | The `blood_linux_users_*` C entry points; provide at an authorized root |
| free helpers | fns | `current_uid`, `lookup_user`, `create_user`, … forward to the provided `LinuxUsers` layer |

## Licence

MIT — see the repository `LICENSE.md`.
