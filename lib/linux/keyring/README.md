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
blood pkg add github:neotales/blood --path lib/linux/keyring
```

Pin a released tag once one is published; this checkout currently
has no git tags, so consume it from a branch commit or a vendored
workspace path.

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

The `Memory` layer keeps keys in plain memory behind a mutex, with
every operation's read-modify-write inside a single lock acquisition
(no snapshot/clone/save-back cycle, so concurrent calls cannot lose
updates or duplicate serials) and payloads wiped before overwrite,
removal, revoke, or invalidate. Serials start at 1000, each key has
a single keyring membership, and `request_key` findings are
**moved** into the destination keyring (the kernel instead links
the key there and keeps the source link — a documented mock
divergence). `add_key` after revoke/invalidate allocates a **new**
serial and drops the dead entry, matching the kernel. Timeouts are
recorded but never enforced, and owners are `uid`/`gid` 0 with perm
`0x3f3f0000` — note a freshly added kernel `"user"` key defaults to
`0x3f010000` on `Live` unless it was staged into `.User` (see §5),
which sets exactly `0x3f3f0000`. `search_keyring` on `Memory` is
direct-only and non-mutating, while on `Live` it searches
recursively through linked sub-keyrings. It is a test/development
double — never use it to hold production secrets.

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
the destination keyring on `Live` (on `Memory` it moves the key's
single membership there). `search_keyring` is read-only on every
layer — it never links a found key into the searched keyring
(`dest_keyring` is `0`, so no write permission is needed and no
membership changes) — and on `Live` it searches recursively through
keyrings linked into the named keyring, while `Memory` matches only
keys linked directly in it. `search_keyring` and `list_keyring`
address keyrings by spec and never return payload bytes.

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
from the keyring. `invalidate_key` is `KEYCTL_INVALIDATE`: the key
is scheduled for garbage collection and unlinked from its keyrings
as GC proceeds (it requires `search`-class permission on the key),
so later reads typically fail with `ENOKEY`/`EACCES`, never
`EKEYREVOKED` — do not expect `Revoked` from it. The `Memory` layer
instead keeps the entry flagged invalidated and reports `Expired`
until the key is unlinked; that, and the recursive-vs-direct search
difference above, are the documented `Live`/`Memory` divergences to
keep in mind when writing tests against the mock.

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
| `KeyringSpec.Thread` | `-1` (`KEY_SPEC_THREAD_KEYRING`) | Calling thread only — caveat: Blood tasks may migrate between worker threads, so prefer `.Process` unless true per-thread storage is intended |
| `KeyringSpec.Process` | `-2` (`KEY_SPEC_PROCESS_KEYRING`) | Dies with the process; thread-group only |
| `KeyringSpec.Session` | `-3` (`KEY_SPEC_SESSION_KEYRING`) | Same session; only when a session keyring was installed (absent in many containers/systemd units) |
| `KeyringSpec.User` | `-4` (`KEY_SPEC_USER_KEYRING`) | All processes of the UID, until removed or reboot; `Live` adds via a staging keyring (below) |
| `KeyringSpec.UserSession` | `-5` (`KEY_SPEC_USER_SESSION_KEYRING`) | Per-user session keyring |
| `KeyringSpec.Id(serial)` | the serial | An existing keyring by kernel serial |

Adding to `.User` on `Live` needs care: a key added directly to the
user keyring is not possessed by the calling process, so the kernel
applies view-only default permissions (`0x3f010000`) and the key
becomes unreadable and undeletable in environments where the user
keyring is not linked into the process/session keyring (containers,
systemd units without `pam_keyinit`). `native_add_key` therefore
stages `.User` keys in a fresh temporary keyring linked into
`KEY_SPEC_PROCESS_KEYRING` (where the process possesses them),
grants possessor+owner-only permissions (`0x3f3f0000`) with
`KEYCTL_SETPERM`, links the key into the user keyring with
`KEYCTL_LINK`, unlinks it from staging, and revokes-before-unlinks
the staging keyring — the same sequence `vaeljs` uses. Callers of
the raw `Sys.blood_keyring_add_key` entry point bypass this staging
and keep the view-only caveat.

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
`ENOKEY`/`ENOENT` → `NotFound`, `EACCES`/`EPERM`/`EKEYREJECTED` →
`AccessDenied`, `EKEYREVOKED` → `Revoked`, `EKEYEXPIRED` → `Expired`,
`EDQUOT`/`ENOSPC` → `QuotaExceeded`, `EINVAL` → `InvalidArgument`,
anything else → `Syscall(errno)`. POSIX errnos are matched through
the target's own `std.os` constants and the C shim reads
`<errno.h>`, so those stay correct on any Linux target; the
key-specific errnos (`ENOKEY` 126, `EKEYEXPIRED` 127,
`EKEYREVOKED` 128, `EKEYREJECTED` 129, `EDQUOT` 122) have no
`std.os` constants and use the asm-generic numbering shared by
generic-Linux targets (x86_64, arm64, riscv64, s390x, …) — on
MIPS/SPARC/Alpha/PA-RISC those key-specific codes may differ and
fall through to `Syscall(errno)` instead. Both `KeyringError` and
`KeyringSpec` implement `std.Show` (`KeyringError` shows its
secret-free `describe()` text).

Validation happens before any native call on every layer: an empty
key type or description, a NUL in either, a type over 255 bytes, or
a description over 4095 bytes fails with `InvalidArgument` (the
length caps match the C shim's buffers). The kernel `"user"` key
type additionally rejects empty payloads (`InvalidArgument` on
every layer) and caps payloads at 32 767 bytes regardless of
destination keyring; oversized `"user"` writes fail with
`QuotaExceeded` before any syscall.

`request_key` notes: this package passes no callout string to the
kernel, so a description that matches no existing key fails with
`NotFound` instead of invoking a `/sbin/keyctl` upcall program.

## Testing

```sh
blood test lib/linux/keyring
blood check
blood lint lib/linux/keyring
```

The suite exercises `KernelKeyring.Memory` end to end (spec raw IDs,
describe parsing including semicolons in descriptions, add/read/
request/update/describe/list/search/timeout, duplicate-add updates,
revoke/invalidate/unlink lifecycles, new-serial re-add after
revoke/invalidate, "user" payload and type/description length
limits, direct-only non-mutating search, serial uniqueness under
churn, invalid-argument and not-found rejections, errno mapping
(including the `i64.MIN` saturation regression), host-endian serial
decoding with trailing-byte rejection, `std.Show` output, error
redaction, and provide-scope isolation) and asserts that the native
surface and the `Live` layer probe safely on every platform:
`Unsupported` off Linux. On Linux with keyrings available, three
additional tests run against real keyrings with `defer` cleanup
(revoke-before-unlink), so they leave no residue: the full lifecycle
against the *process* keyring (`add_key("user", …)`, `request_key`,
`read_key` including a shrink-after-grow read, `update_key`,
`describe_key`, `list_keyring`, `search_keyring`, `set_timeout`,
then revoke + unlink); a recursive-search test proving `Live`
search finds a key nested in a linked child keyring without linking
it into the searched keyring; and a `.User` staging test proving a
user-scope key stays readable/updatable through the
staging + `KEYCTL_SETPERM` + `KEYCTL_LINK` sequence. The C shim's
`NULL`-pointer/length guards, range-checked casts, and
`errno == 0` guard are pinned by compiling `c/keyring.c` clean under
`gcc -std=c11 -Wall -Wextra -Wpedantic -Wconversion
-Wsign-conversion -Wshadow -Wstrict-prototypes` (the Blood API
cannot express a `(NULL, len > 0)` pair).

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `KEY_SPEC_THREAD_KEYRING` … `KEY_SPEC_USER_SESSION_KEYRING` | consts | `-1i32` … `-5i32` |
| `KeyringSpec` | enum | `Thread`, `Process`, `Session`, `User`, `UserSession`, `Id(i32)`; `raw() -> i32`; derives `std.Show` |
| `KeyDescription` | struct | `key_type`, `uid`, `gid`, `perm`, `description` |
| `parse_key_description` | fn | Parses `type;uid;gid;perm_hex;description`, semicolons in description included |
| `KeyringError` | enum | `Unsupported`, `NotFound`, `AccessDenied`, `Revoked`, `Expired`, `QuotaExceeded`, `InvalidArgument`, `Syscall(i32)`; `describe()` is secret-free and `std.Show` delegates to it |
| `KernelKeyring` | service | `is_available`, `add_key`, `request_key`, `read_key`, `update_key`, `unlink_key`, `revoke_key`, `invalidate_key`, `set_timeout`, `describe_key`, `list_keyring`, `search_keyring` |
| `KernelKeyring.Live` | layer | Native kernel keyring (`SYS_add_key` / `SYS_request_key` / `SYS_keyctl`); needs `Sys` provided alongside |
| `KernelKeyring.Memory` | layer | Deterministic in-memory mock (tests only) |
| `is_available` / `add_key` / … / `search_keyring` | fns | Free `needs { KernelKeyring }` forwarding helpers (`search_keyring` takes the keyring last) |
| `Sys` | extern service | The `blood_keyring_*` C entry points; provide at an authorized root |
