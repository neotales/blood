# neotales.os.user

User and group account lookups — a Blood port of Go's `os/user`
package — for Linux, macOS, and Windows. Lookups run through small
per-platform C shims linked by `package.blood`'s `ffi` declaration:

- **Unix** (`c/os_user_unix.c`, Linux and macOS): `getpwuid_r`,
  `getpwnam_r`, `getgrnam_r`, `getgrgid_r`, and `getgrouplist`.
- **Windows** (`c/os_user_win.c`): `OpenProcessToken` +
  `GetTokenInformation` (`TokenUser`, `TokenPrimaryGroup`,
  `TokenGroups`), `LookupAccountSidW` / `LookupAccountNameW`,
  `ConvertSidToStringSidW` / `ConvertStringSidToSidW`,
  `GetUserProfileDirectoryW`, and `GetUserNameExW` for the display
  name. Linked against `advapi32`, `secur32`, and `userenv`.

All lookups go through the mockable [`UserDb`](#the-userdb-service)
service, so downstream code can run against the in-memory
[`UserDb.Mock`](#testing-with-userdbmock) in tests instead of the host
operating system.

## Install

This package lives at `lib/os/user` in the `neotales/blood` workspace
(`package.blood` declares `neotales.os.user` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/os/user
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.os.user", allow_ffi: true }
```

All symbols live in the `neotales.os.user` namespace. The examples below are
written as a consumer in another namespace would write them.

> Blood's crypto and TLS packages are unaudited pre-alpha; nothing in
> this package uses them. This package only reads the account
> database — it never creates, modifies, or deletes accounts.

## Types

```blood
pub struct User {
    pub uid: str,
    pub gid: str,
    pub username: str,
    pub name: str,
    pub home_dir: str,
}

pub struct Group {
    pub gid: str,
    pub name: str,
}
```

(The definitions above are illustrative — see the API overview.)

Platform differences:

| Field | Unix | Windows |
|---|---|---|
| `User.uid` / `User.gid` | decimal strings (`"1000"`) | SID strings (`"S-1-5-21-...-1001"`) |
| `User.username` | login name (`"ada"`) | `DOMAIN\name` when a domain is present |
| `User.name` | gecos display name up to the first comma (`""` when unset) | display name for the current user, else the account name |
| `User.home_dir` | passwd home directory | profile directory (`GetUserProfileDirectoryW` for the current user; the `ProfileList` registry value otherwise, best effort — read unexpanded with `RRF_NOEXPAND` and size-capped, then expanded against the current process environment, so a literal `%USERPROFILE%` for another user resolves against the current user) |
| `User.gid` | primary gid | primary group SID for the current user; **empty** for other accounts |
| `Group.gid` | decimal string | SID string |
| `Group.name` | group name | `DOMAIN\name` when a domain is present |

## Examples

### 1. The current user

`current()` is the account of the current process (`geteuid()` on
Unix, the process token's user on Windows). `UserDb.Live` is the
service's default layer, so a `main` that needs `UserDb` is wired to
it automatically; in tests, provide the layer explicitly.

```blood
pub fn whoami() -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let cur = neotales.os.user.current()?
    "user ${cur.username} (uid ${cur.uid}) lives in ${cur.home_dir}"
}

test "whoami" {
    provide { neotales.os.user.UserDb.Live } {
        let greeting = whoami()?
        assert !greeting.is_empty()
    }
}
```

### 2. Look up by name or id, and round-trip

```blood
pub fn same_account() -> bool needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let cur = neotales.os.user.current()?
    let by_name = neotales.os.user.lookup(cur.username)?
    let by_id = neotales.os.user.lookup_id(cur.uid)?
    by_name == cur && by_id == cur
}

test "round trips" {
    provide { neotales.os.user.UserDb.Live } {
        assert same_account()?
    }
}
```

### 3. Groups and memberships

```blood
pub fn primary_group_name() -> str needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let cur = neotales.os.user.current()?
    let primary = neotales.os.user.lookup_group_id(cur.gid)?
    primary.name.clone()
}

pub fn my_groups() -> Vec<str> needs { neotales.os.user.UserDb } fails { neotales.os.user.UserError } {
    let cur = neotales.os.user.current()?
    neotales.os.user.group_ids(cur)?
}

test "groups" {
    provide { neotales.os.user.UserDb.Live } {
        assert !primary_group_name()?.is_empty()
        let cur = neotales.os.user.current()?
        assert my_groups()?.contains(cur.gid)
    }
}
```

`group_ids` includes the primary group, without duplicates. On
Windows it is exact for the current user (the token's groups plus the
primary group); for any other user it returns just the primary gid
carried by the `User` record, and fails with `Unsupported` when that
gid is empty — there is no portable way to read another user's token.
Identity is decided strictly: when `user.uid` is present it must equal
the current user's SID exactly (a matching username alone never
promotes a different uid to the current user); only with no uid does a
strict full-name (`DOMAIN\name`) comparison apply. See
[`UserDb.Mock`](#testing-with-userdbmock) for exact memberships in
tests.

### 4. Handle unknown accounts

Each lookup fails with the matching `UserError` variant carrying the
input the caller supplied. `describe()` returns a redacted one-liner
that never echoes names or ids.

```blood
pub fn describe_lookup(name: str) -> str needs { neotales.os.user.UserDb } {
    try { neotales.os.user.lookup(name)?; "found" } catch {
        err => err.describe()
    }
}

test "unknown user" {
    provide { neotales.os.user.UserDb.Live } {
        assert describe_lookup("os-user-definitely-not-a-user-zzz") == "unknown user"
    }
}
```

## The `UserDb` service

Every operation is available twice: as a `UserDb` op
(`UserDb.current()`, `UserDb.lookup(name)`, …) and as a free helper
of the same name in the `neotales.os.user` namespace (`neotales.os.user.current()`,
…) that forwards to the service. Both need `neotales.os.user.UserDb` and fail
with `neotales.os.user.UserError`.

- `current() -> User` — the current process's account. Fails with
  `UnknownUserId` when the effective user has no account entry.
- `lookup(username) -> User` — by username (`DOMAIN\name` also
  accepted on Windows). Fails with `UnknownUser` for a missing or
  empty name, or a name that belongs to a group.
- `lookup_id(uid) -> User` — by id: a decimal uid on Unix (anything
  non-decimal, signed, or overflowing matches nothing), a SID string
  on Windows. Fails with `UnknownUserId`.
- `lookup_group(name) -> Group` — by group name. Fails with
  `UnknownGroup`.
- `lookup_group_id(gid) -> Group` — by group id (decimal gid on
  Unix, SID string on Windows). Fails with `UnknownGroupId`.
- `group_ids(user) -> Vec<str>` — the user's group ids including the
  primary group, without duplicates (see the Windows rules in §3).
  On Unix the username is verified against the account database first,
  so it fails with `UnknownUser` when `user.username` names no account
  (even when `user.gid` is a valid decimal); a verified user whose
  `gid` is empty or unparseable falls back to the passwd primary gid.
  On Windows a non-current user is not verified: the result is the
  `gid` carried by `user`, or `Unsupported` when it is empty.

Wire the live database explicitly in tests and other roots:

```blood
provide { neotales.os.user.UserDb.Live } {
    // UserDb ops and the free helpers now read the host OS.
}
```

`UserDb.Live` is also the service's default layer
(`pub service UserDb default UserDb.Live`), so an eligible `main`
that declares `needs { neotales.os.user.UserDb }` is wired to the host
database without an explicit `provide`.

## Testing with `UserDb.Mock`

`UserDb.Mock` answers every operation from an in-memory `MockDb` and
never touches the host operating system, so downstream tests are
deterministic on Linux, macOS, and Windows alike. `MockDb.new(cur)`
starts with `cur` as both the current user and the only known
account; chain `with_user`, `with_group`, and `with_group_ids` to add
accounts, groups, and recorded memberships (keyed by user id;
recording memberships again for the same id replaces the earlier
record, and returned memberships are deduplicated). Lookup
rules mirror the live layer: usernames and group names match
exactly; ids match exactly or as equal decimal numbers (`"01001"`
finds uid `"1001"`, as the Unix lookup does); absent memberships fall
back to a known account's primary gid; misses fail with the same
`Unknown*` errors.

```blood
test "mock user db" {
    let ada = neotales.os.user.User {
        uid: "1000",
        gid: "1000",
        username: "ada",
        name: "Ada Lovelace",
        home_dir: "/home/ada",
    }
    let grace = neotales.os.user.User {
        uid: "1001",
        gid: "1001",
        username: "grace",
        name: "Grace Hopper",
        home_dir: "/home/grace",
    }
    let data = neotales.os.user.MockDb.new(ada)
        .with_user(grace)
        .with_group(neotales.os.user.Group { gid: "27", name: "sudo" })
        .with_group_ids("1000", ["1000", "27"])
    provide { neotales.os.user.UserDb.Mock(data) } {
        assert neotales.os.user.current()? == ada
        assert neotales.os.user.lookup("grace")? == grace
        assert neotales.os.user.lookup_id("01001")? == grace
        assert neotales.os.user.lookup_group_id("27")?.name == "sudo"
        assert neotales.os.user.group_ids(ada)? == ["1000", "27"]
        assert neotales.os.user.group_ids(grace)? == ["1001"]
    }
}
```

(The equality assertions above rely on the derived `Eq` on `User` and
`Group`.)

## API overview

- **Types** (`types.blood`): `User` (`uid`, `gid`, `username`, `name`,
  `home_dir`), `Group` (`gid`, `name`), both `@derive(Eq)` with all
  fields `pub`. `UserError`: `UnknownUser(str)`, `UnknownUserId(str)`,
  `UnknownGroup(str)`, `UnknownGroupId(str)`, `SystemError(str)`,
  `Unsupported`; `UserError.describe(err)` is a redacted one-liner.
- **Service** (`service.blood`): `UserDb` (default layer
  `UserDb.Live`) with ops `current`, `lookup`, `lookup_id`,
  `lookup_group`, `lookup_group_id`, `group_ids`, each
  `fails { UserError }`; the free helpers of the same names forward to
  the service (`needs { UserDb }`).
- **Layers**: `UserDb.Live` (host OS via the C shims),
  `UserDb.Mock(move data: MockDb)` (in-memory). `MockDb`:
  `new(current_user)`, `with_user`, `with_group`,
  `with_group_ids(uid, gids)` (each returns the updated `MockDb`),
  fields `current_user`, `users`, `groups`, `memberships`.
- **Native shims** (`c/`): `os_user_unix.c` (Linux/macOS) and
  `os_user_win.c` (Windows), sharing one buffer ABI — inputs as
  `(ptr, len)` byte ranges, outputs as NUL-separated fields, negative
  returns for unknown/system/unsupported/too-large outcomes. The
  exported symbols are `blood_os_user_*` (declared in
  `package.blood`'s `ffi.symbols`).

## Security notes

- Lookups are read-only queries of the account database. Names and
  ids passed in are validated by the shims (embedded NULs and inputs
  over 4096 bytes match nothing; Unix ids must be decimal and fit in
  32 bits) and are never executed, opened as paths, or logged by this
  package.
- `UserError` payloads carry the caller's lookup input for programmatic
  handling. Print `describe()` output — which never echoes names or
  ids — anywhere the input might be sensitive, and route the payload
  only to destinations authorised to receive it.
- Account data identifies people (usernames, home directories,
  display names). Treat `User`/`Group` values as personal data: do
  not log them wholesale.
- The Windows `group_ids` fallback for non-current users returns only
  the primary gid; do not treat it as a complete membership list for
  authorisation decisions. Use `UserDb.Mock` memberships in tests, or
  an administrator-approved token query, where exactness matters.
- On Windows, of the accounts this package can describe, only the
  current user's record carries a primary group SID and a display
  name; other accounts' `gid` may be empty by design.

## Test

```sh
blood test lib/os/user
blood check lib/os/user
blood lint lib/os/user
```

The suite runs the live lookups against the host OS (current user,
name/id and group round-trips, group memberships, unknown-account
failures) plus fully deterministic `UserDb.Mock` cases.

## Licence

MIT — see the repository `LICENSE.md`.
