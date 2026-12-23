# neotales.linux.keyring

Linux kernel key-retention service access for Blood: add, request,
read, update, describe, list, and search kernel keys, and revoke,
invalidate, unlink, and set timeouts on them, by invoking the
`add_key` / `request_key` / `keyctl` syscalls directly
(`SYS_add_key` / `SYS_request_key` / `SYS_keyctl` via
`<sys/syscall.h>`, in `c/keyring.c`) — no external `libkeyutils`
dependency, no dynamic loading.

> **Not the D-Bus Secret Service.** This package talks to the
> *Linux kernel* keyring (kernel serials, `KEYCTL_*` operations,
> process/session/user keyring scopes). For the GNOME Keyring /
> KWallet Secret Service over D-Bus (`secret_password_*_sync`), use
> [`neotales.linux.libsecret`](../libsecret/README.md) instead. The
> two share no storage, no daemon, and no API shape.

| Platform | Behavior |
| --- | --- |
| Linux | Native kernel keyring via `c/keyring.c` (`#ifdef __linux__` branch: `SYS_add_key` / `SYS_request_key` / `SYS_keyctl` syscalls) |
| macOS / Windows | Same file with `__linux__` undefined: `is_available()` is `false`, every other native call fails with `KeyringError.Unsupported` (`-ENOSYS`) |

## Install

This package lives at `lib/linux/keyring` in the `neotales/blood` workspace
(`package.blood` declares `neotales.linux.keyring` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/linux/keyring
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.linux.keyring", allow_ffi: true }
```

All symbols live in the `neotales.linux.keyring` namespace. Examples below are
written as a consumer in another namespace would write them.

The Linux shim needs no headers beyond the C library's own
`<sys/syscall.h>` (the `KEYCTL_*` and `KEY_SPEC_*` numbers are defined
locally in the shim), so the package compiles on a stock runner and
calls the real kernel whenever keyrings are permitted in the
environment (some containers/seccomp profiles deny `keyctl`, in which
case `is_available()` is `false` and operations fail cleanly).

## Wiring a keyring

Operations go through the `KernelKeyring` service. Provide one layer
at the root (typically `main` or a test):

```blood
// Native kernel keyring. On macOS/Windows this layer reports
// Unsupported instead of touching any keyring.
provide { neotales.linux.keyring.Sys, neotales.linux.keyring.KernelKeyring.Live } { ... }

// Deterministic in-memory mock: identical validation and error
// shapes. Use it in tests and on any platform.
provide { neotales.linux.keyring.KernelKeyring.Memory } { ... }
```

The `Memory` layer keeps keys in plain memory behind a mutex: serials
start at 1000, each key has a single keyring membership,
`request_key` findings are linked into the destination keyring,
timeouts are recorded but never enforced, and owners are `uid`/`gid`
0 with perm `0x3f3f0000`. It is a test/development double — never use
it to hold production secrets.

## Examples

### 1. Store a key in the process keyring and read it back

The process keyring (`KEY_SPEC_PROCESS_KEYRING`, `KeyringSpec.Process`)
dies with the process and is always present when keyrings work, which
makes it the isolated scope for tests and short-lived credentials.
Keys are addressed afterwards by their kernel serial (`i32`).

```blood
pub fn store_and_read() -> Vec<u8> needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    let id = neotales.linux.keyring.KernelKeyring.add_key("user", "myapp/api-key", std.bytes.of_str("s3cr3t"), .Process)?
    neotales.linux.keyring.KernelKeyring.read_key(id)?
}
// store_and_read()? == std.bytes.of_str("s3cr3t")
```

### 2. Request, search, and list — without touching payloads

`request_key` looks a key up by type + description and links it into
the destination keyring. `search_keyring` and `list_keyring` address
keyrings by spec and never return payload bytes.

```blood
pub fn find_my_key() -> i32 needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    let id = neotales.linux.keyring.KernelKeyring.request_key("user", "myapp/api-key", .Process)?
    assert neotales.linux.keyring.KernelKeyring.search_keyring("user", "myapp/api-key", .Process)? == id
    assert neotales.linux.keyring.KernelKeyring.list_keyring(.Process)?.contains(id)
    id
}
```

### 3. Describe a key (secret-free metadata)

`describe_key` returns the parsed `KEYCTL_DESCRIBE` string
(`type;uid;gid;perm_hex;description`). `parse_key_description` is the
same parser, exported for describe strings obtained elsewhere; only
the first four `;` separate fields, so descriptions containing
semicolons survive intact.

```blood
pub fn describe_my_key(id: i32) -> neotales.linux.keyring.KeyDescription needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    let desc = neotales.linux.keyring.KernelKeyring.describe_key(id)?
    assert desc.key_type == "user"
    assert desc.description == "myapp/api-key"
    desc
}

pub fn parse_one() -> neotales.linux.keyring.KeyDescription fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.parse_key_description("user;1000;1000;3f3f0000;my;desc;with;semis")?
}
// parse_one()?.description == "my;desc;with;semis"
```

### 4. Update, expire, and destroy a key

`set_timeout` sets a key's lifetime in seconds (`0` clears it).
Destruction order matters in the kernel: **revoke before unlink**,
while the link still grants possession — `revoke_key` makes the
payload permanently unreadable, then `unlink_key` removes the serial
from the keyring. `invalidate_key` is the softer `KEYCTL_INVALIDATE`
(garbage-collectable, payload no longer readable).

```blood
pub fn rotate_and_drop(id: i32) -> () needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.KernelKeyring.update_key(id, std.bytes.of_str("rotated"))?
    neotales.linux.keyring.KernelKeyring.set_timeout(id, 3600u32)?
    neotales.linux.keyring.KernelKeyring.revoke_key(id)?
    neotales.linux.keyring.KernelKeyring.unlink_key(id, .Process)?
}
```

### 5. Choose a keyring scope

| Spec | Raw | Lifetime / sharing |
| --- | --- | --- |
| `KeyringSpec.Thread` | `-1` (`KEY_SPEC_THREAD_KEYRING`) | Calling thread only |
| `KeyringSpec.Process` | `-2` (`KEY_SPEC_PROCESS_KEYRING`) | Dies with the process; thread-group only |
| `KeyringSpec.Session` | `-3` (`KEY_SPEC_SESSION_KEYRING`) | Same session; only when a session keyring was installed (absent in many containers/systemd units) |
| `KeyringSpec.User` | `-4` (`KEY_SPEC_USER_KEYRING`) | All processes of the UID, until removed or reboot |
| `KeyringSpec.UserSession` | `-5` (`KEY_SPEC_USER_SESSION_KEYRING`) | Per-user session keyring |
| `KeyringSpec.Id(serial)` | the serial | An existing keyring by kernel serial |

The constants `KEY_SPEC_THREAD_KEYRING` … `KEY_SPEC_USER_SESSION_KEYRING`
and `KeyringSpec.raw()` expose the same values.

### 6. Use the free forwarding helpers

`neotales.linux.keyring.is_available`, `.add_key`, `.request_key`,
`.read_key`, `.update_key`, `.unlink_key`, `.revoke_key`,
`.invalidate_key`, `.set_timeout`, `.describe_key`,
`.list_keyring`, and `.search_keyring(key_type, description, keyring)`
are the package-level names; each needs `{ KernelKeyring }` and
forwards to the service, so the same call works against `Live`
(with `neotales.linux.keyring.Sys` provided alongside it at the
root) and against `Memory` in tests. The `Sys`-level native
implementations behind `Live` are private.

```blood
pub fn probe() -> bool needs { neotales.linux.keyring.KernelKeyring } {
    neotales.linux.keyring.is_available()
}
```

## Errors and secret hygiene

Every failure is a `KeyringError` (`Unsupported`, `NotFound`,
`AccessDenied`, `Revoked`, `Expired`, `QuotaExceeded`,
`InvalidArgument`, `Syscall(i32)`). Errors never contain key
payloads, descriptions, or types — `Syscall` carries only the
numeric errno, and `describe()` renders only that errno number —
so an error value is safe to log.

Kernel errnos map as follows: `ENOSYS`/`EOPNOTSUPP` → `Unsupported`,
`ENOKEY`/`ENOENT` → `NotFound`, `EACCES`/`EPERM` → `AccessDenied`,
`EKEYREVOKED` → `Revoked`, `EKEYEXPIRED` → `Expired`,
`EDQUOT`/`ENOSPC` → `QuotaExceeded`, `EINVAL` → `InvalidArgument`,
anything else → `Syscall(errno)`.

Validation happens before any native call on every layer: an empty
key type, an empty type or description, or a NUL in either fails with
`InvalidArgument`.

`request_key` notes: this package passes no callout string to the
kernel, so a description that matches no existing key fails with
`NotFound` instead of invoking a `/sbin/keyctl` upcall program. The
kernel `"user"` key type caps payloads at 32 767 bytes regardless of
destination keyring; oversized writes surface as kernel errors.

## Testing

```sh
blood test lib/linux/keyring
blood check
blood lint lib/linux/keyring
```

The suite exercises `KernelKeyring.Memory` end to end (spec raw IDs,
describe parsing including semicolons in descriptions, add/read/
request/update/describe/list/search/timeout, duplicate-add updates,
revoke/invalidate/unlink lifecycles, invalid-argument and not-found
rejections, error redaction, and provide-scope isolation) and asserts
that the native surface and the `Live` layer probe safely on every
platform: `Unsupported` off Linux. On Linux with keyrings available,
one additional test runs the full lifecycle against the *process*
keyring only — `add_key("user", …)`, `request_key`, `read_key`,
`update_key`, `describe_key`, `list_keyring`, `search_keyring`,
`set_timeout`, then revoke + unlink — with `defer` cleanup
(revoke-before-unlink), so it leaves no residue in any real keyring.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `KEY_SPEC_THREAD_KEYRING` … `KEY_SPEC_USER_SESSION_KEYRING` | consts | `-1i32` … `-5i32` |
| `KeyringSpec` | enum | `Thread`, `Process`, `Session`, `User`, `UserSession`, `Id(i32)`; `raw() -> i32` |
| `KeyDescription` | struct | `key_type`, `uid`, `gid`, `perm`, `description` |
| `parse_key_description` | fn | Parses `type;uid;gid;perm_hex;description`, semicolons in description included |
| `KeyringError` | enum | `Unsupported`, `NotFound`, `AccessDenied`, `Revoked`, `Expired`, `QuotaExceeded`, `InvalidArgument`, `Syscall(i32)`; `describe()` is secret-free |
| `KernelKeyring` | service | `is_available`, `add_key`, `request_key`, `read_key`, `update_key`, `unlink_key`, `revoke_key`, `invalidate_key`, `set_timeout`, `describe_key`, `list_keyring`, `search_keyring` |
| `KernelKeyring.Live` | layer | Native kernel keyring (`SYS_add_key` / `SYS_request_key` / `SYS_keyctl`); needs `Sys` provided alongside |
| `KernelKeyring.Memory` | layer | Deterministic in-memory mock (tests only) |
| `is_available` / `add_key` / … / `search_keyring` | fns | Free `needs { KernelKeyring }` forwarding helpers (`search_keyring` takes the keyring last) |
| `Sys` | extern service | The `blood_keyring_*` C entry points; provide at an authorized root |
