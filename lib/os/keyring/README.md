# neotales.os.keyring

A unified keyring for Blood: one `(service, account)` secret API over
the Windows Credential Manager (`neotales.win.cred`), the Linux Secret Service
(`neotales.linux.libsecret`), and the macOS Keychain (`neotales.darwin.keychain`), with a
deterministic in-memory layer so the same code is tested identically
on every platform. Application code stores and reads secrets through
the `Keyring` service and never learns which native vault answered.

| Platform | Backend (`Backend`) | Native store |
| --- | --- | --- |
| Windows | `WindowsCredentialManager` | `neotales.win.cred.WinCredStore` |
| Linux | `LinuxSecretService` | `neotales.linux.libsecret.SecretStore` |
| macOS | `MacOsKeychain` | `neotales.darwin.keychain.KeychainStore` |
| Tests / development | `Memory` | in-memory (`Keyring.Memory`) |
| Wasm (no native store) | `Unsupported` | — (`Keyring.Auto` fails with `Unavailable`) |

## Install

This package lives at `lib/os/keyring` in the `neotales/blood` workspace
(`package.blood` declares `neotales.os.keyring` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood --path lib/os/keyring
```

Pin a released tag once one is published; this checkout currently
has no git tags, so consume it from a branch commit or a vendored
workspace path.

All three native dependencies are FFI packages, so each dependency
entry must allow it (this is exactly what `lib/os/keyring/package.blood`
declares):

```blood
Dep { name: "neotales.win.cred", allow_ffi: true }
Dep { name: "neotales.linux.libsecret", allow_ffi: true }
Dep { name: "neotales.darwin.keychain", allow_ffi: true }
Dep { name: "neotales.os.keyring", allow_ffi: true }
```

All symbols live in the `neotales.os.keyring` namespace. Examples below are
written as a consumer in another namespace would write them.

## Wiring a keyring

Operations go through the `Keyring` service. Provide one layer at the
root (typically `main` or a test):

```blood
// Native vaults, dispatched by std.os.target() (Windows ->
// WinCredStore, Linux -> SecretStore, macOS -> KeychainStore). Auto
// needs all three store services wired; only the host store is ever
// called, so the off-platform Live layers simply sit unused.
provide { neotales.win.cred.Sys, neotales.win.cred.WinCredStore.Live, neotales.linux.libsecret.Sys, neotales.linux.libsecret.SecretStore.Live, neotales.darwin.keychain.Sys, neotales.darwin.keychain.KeychainStore.Live, neotales.os.keyring.Keyring.Auto } { ... }

// Deterministic in-memory keyring: identical validation, limits, and
// error shapes on every platform. Use it in tests.
provide { neotales.os.keyring.Keyring.Memory } { ... }

// Auto over the three native Memory stores: the cross-platform test
// wiring. Auto still dispatches to the host store, so this exercises
// the real adapter against a deterministic double on Linux, macOS,
// and Windows alike.
provide { neotales.win.cred.WinCredStore.Memory, neotales.linux.libsecret.SecretStore.Memory, neotales.darwin.keychain.KeychainStore.Memory, neotales.os.keyring.Keyring.Auto } { ... }
```

To pin one backend explicitly on any platform, provide its store
plus the matching layer — `neotales.os.keyring.Keyring.WinCred` (needs
`neotales.win.cred.WinCredStore`), `neotales.os.keyring.Keyring.LibSecret` (needs
`neotales.linux.libsecret.SecretStore`), or `neotales.os.keyring.Keyring.OsxKeychain` (needs
`neotales.darwin.keychain.KeychainStore`) — each with either its `.Live` layer
(`Sys` provided alongside) or its `.Memory` layer for tests.

The `Memory` layers keep secrets in plain memory behind a mutex.
They are test/development doubles — never use them to hold
production secrets.

## Backend mapping

`Keyring.Auto` dispatches on `std.os.target()`; the explicit layers
skip the dispatch. Each backend encodes the same (`service`,
`account`) identity natively:

| | Windows (`WinCred`) | Linux (`LibSecret`) | macOS (`OsxKeychain`) |
| --- | --- | --- | --- |
| Store | `neotales.win.cred.WinCredStore` | `neotales.linux.libsecret.SecretStore` | `neotales.darwin.keychain.KeychainStore` |
| Identity encoding | Target `"${service}/${account}"`, user name = account, generic credential | Generic schema `org.freedesktop.Secret.Generic` with `service` + `username` attributes, default collection | Generic-password item keyed by `service` + `account`, always in the **Data Protection keychain** (`kSecUseDataProtectionKeychain=true`) — items in the legacy file-based keychain are invisible |
| Label | Credential comment if set, else the target name | `"${service}/${account}"` | `"${service}/${account}"` |
| `list(.Some(svc))` filter | Wildcard `"${svc}/*"` over target names, then exact-service post-filter (ASCII case-insensitive) | Exact `service` attribute | Exact service |
| `list` result conversion | Target split back into service/account (the user name written by `set` is preferred, so `/` inside the **account** round-trips; only `Generic` credentials surface) | `service`/`username` attributes read out of each item | `service`/`account` taken from each item |

`list(.None)` — and `list(.Some(""))`, normalized identically on
every backend — lists every entry this shape can see. On Linux that
means every generic-schema item visible to the session, not only
items written through this package.

The unified operations, identities, and limits are identical
everywhere: identity is the exact (`service`, `account`) pair
(Windows target matching additionally inherits `neotales.win.cred`'s ASCII
case-insensitivity), `set` upserts, and secrets are capped at
`MAX_SECRET_BYTES` (2560 bytes — see Errors). Identifiers are
1..=`MAX_IDENTIFIER_BYTES` (1024) bytes with no ASCII control bytes,
and a `service` (or list filter) may not contain `/` or `*` —
otherwise two identities such as `("a/b", "c")` and `("a", "b/c")`
would collide on the single Windows target `"a/b/c"`, and a `*`
would act as a wildcard in a filtered Windows `list`. Accounts may
contain `/`. On Wasm, `Keyring.Auto` reports `Backend.Unsupported`
and every operation fails with `Unavailable` (a `Keyring.Memory`
layer still works there and reports `.Memory`).

## Examples

### 1. Store and read a text secret

`set_text` stores the UTF-8 bytes of the secret; `get_text` decodes
them back, returning `None` for non-UTF-8 secrets.

```blood
pub fn store_key() -> str needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.set_text("com.myapp", "alice", "s3cr3t")?
    neotales.os.keyring.get_text("com.myapp", "alice")? ?? ""
}
// store_key()? == "s3cr3t"
```

### 2. Raw-byte secrets and wiping

Secrets are opaque binary-safe bytes up to `MAX_SECRET_BYTES`.
`Secret` is a hygiene wrapper around a read result: `as_bytes()`
borrows the bytes, `to_text()` decodes UTF-8 or returns `None`, and
`wipe()` overwrites the bytes with zeros and clears the blob. Call
it on values you own when a secret is no longer needed. Adopt a
`get` result with `Secret.from_vec` (moved, no extra copy) rather
than `Secret.new` (which clones and would leave the temporary from
`get` unwiped). `Secret`'s `std.Show` is redacted
(`Secret { bytes: <redacted len=N> }`), and its derived `Eq` is not
constant-time — do not compare secrets with `==` for authentication.

```blood
pub fn store_blob() -> () needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.set("com.myapp", "blob", [255u8, 0u8, 1u8])?
    let secret = neotales.os.keyring.Secret.from_vec(neotales.os.keyring.get("com.myapp", "blob")?)
    assert secret.to_text() == .None
    secret.wipe()
}
```

### 3. List entries without touching secrets

`list` returns secret-free `Entry` rows — service, account, and
label, never secret bytes — optionally restricted to one exact
service.

```blood
pub fn my_accounts() -> Vec<str> needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    let out: Vec<str> = []
    for entry in neotales.os.keyring.list(.Some("com.myapp"))? {
        out.push(entry.account.clone())
    }
    out
}
```

### 4. Remove a secret

`delete` removes the entry for (`service`, `account`) and fails with
`KeyringError.NotFound` when none exists (as does `get`).

```blood
pub fn drop_key() -> () needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.delete("com.myapp", "alice")?
}
```

### 5. Probe availability and backend

`is_available()` reports whether the backing vault is usable in this
session (always `true` for `Memory`); `backend()` reports which
store the layer is backed by. `Auto` reports the host platform's
backend even when a test double backs the dispatch (`Unsupported`
on Wasm, where `is_available()` is `false`).

```blood
pub fn probe() -> (bool, neotales.os.keyring.Backend) needs { neotales.os.keyring.Keyring } {
    (neotales.os.keyring.is_available(), neotales.os.keyring.backend())
}
```

### 6. Talk to the service surface directly

The free helpers above delegate to the `Keyring` service methods
(`Keyring.set`, `Keyring.get`, `Keyring.delete`, `Keyring.list`,
`Keyring.is_available`, `Keyring.backend`); call either shape. Text
conveniences exist only as free helpers (`set_text` / `get_text`),
mirroring the native packages.

## Errors and secret hygiene

Every failure is a `KeyringError` (`NotFound`, `AccessDenied`,
`Unavailable`, `Locked`, `InvalidInput`, `PayloadTooLarge`,
`BackendError(str)`). Errors never contain secret bytes, service
names, or account names — `BackendError` carries only a backend
`describe()` string with at most a numeric code — so an error value
is always safe to log. `KeyringError.describe()` renders a short,
secret-free message, and `std.Show` is implemented for
`KeyringError` (delegating to `describe()`), `Backend` and `Entry`
(derived), and `Secret` (redacted to its byte length), so
interpolating any of them is safe.

Validation happens before any backend call on every layer: an
empty, over-1024-byte, or control-bearing (including NUL) service
or account, a service containing `/` or `*`, or a list filter
containing a control byte, `/`, or `*`, is `InvalidInput`, and a secret over
2560 bytes is `PayloadTooLarge`. The limit is the Windows Credential Manager blob
limit (`neotales.win.cred.MAX_SECRET_BYTES`), the binding constraint across
backends; enforcing it everywhere keeps `PayloadTooLarge` identical
on every platform. Callers who need larger blobs should use the
native packages directly (below).

Backend errors map onto the unified variants as follows:

| Unified | Windows (`CredError`) | Linux (`SecretError`) | macOS (`KeychainError`) |
| --- | --- | --- | --- |
| `NotFound` | `NotFound` | `NotFound` | `NotFound` |
| `AccessDenied` | `AccessDenied` | `AccessDenied` | `AuthFailed` |
| `Unavailable` | `UnsupportedPlatform` | `UnsupportedPlatform`, `LibraryUnavailable`, `DaemonUnavailable` | `UnsupportedPlatform` |
| `Locked` | `Locked` | `Locked` | `InteractionNotAllowed` |
| `InvalidInput` | `InvalidTarget` | `InvalidAttribute` | `InvalidInput` |
| `PayloadTooLarge` | `PayloadTooLarge` (and the unified pre-check) | unified pre-check | unified pre-check |
| `BackendError(message)` | `SystemError(code)` | `SystemError(code)` | `SystemError(code)`, `DuplicateItem` |

Platform notes, in brief (see the native package READMEs for the
full story): on Windows the vault needs an interactive logon session
— headless SSH sessions report locked/unavailable instead of
crashing. On Linux the native layer needs `libsecret-1.so.0`, a
session bus (`DBUS_SESSION_BUS_ADDRESS`), and a Secret Service
daemon (GNOME Keyring, KWallet, …); without them it reports
`Unavailable`, as it does when a lookup exceeds the native layer's
5-second timeout. On macOS a locked keychain that would need user
interaction surfaces as `Locked` — but note the native layer does
not suppress Security.framework UI, so in an interactive session a
locked keychain or ACL-gated item may instead display a
SecurityAgent prompt and block. macOS items always live in the Data
Protection keychain (see Backend mapping).

## Native packages

This package is the portable surface. For OS-specific capabilities
it deliberately does not unify — credential types and persistence,
custom schemas/collections/labels, internet-password items, access
groups, the raw `Sys` FFI surfaces — use the native packages
directly:

- [`lib/win/cred`](../../win/cred/README.md) — Windows Credential
  Manager: `CredType`, `Persist`, wildcard enumeration, the
  `WinCredStore` service and `neotales.win.cred.Sys` surface.
- [`lib/linux/libsecret`](../../linux/libsecret/README.md) — Linux Secret Service:
  arbitrary `Schema`/`Attribute` sets, collections, and the
  `SecretStore` service and `neotales.linux.libsecret.Sys` surface.
- [`lib/darwin/keychain`](../../darwin/keychain/README.md) — macOS Keychain:
  generic and internet password classes, access groups, the
  `KeychainStore` service and `neotales.darwin.keychain.Sys` surface.

## Testing

```sh
blood test   # cross-platform suite in src/keyring_tests.blood
blood check
blood lint
```

The suite (22 tests) exercises `Keyring.Memory` end to end —
availability/backend, `set`/`set_text`, `get`/`get_text`, binary
secrets, overwrite, service/account isolation, `list(.None)` and
`list(.Some("svc"))`, `list_accounts`, delete (remaining entries
stay readable; `list` order after a delete is unspecified — the
memory layer swap-removes, like the native `.Memory` stores),
`NotFound`, empty/NUL/control identity rejection, the
`/`-and-`*`-in-service and 1024-byte identifier rules, the payload
limit, provide-scope isolation, the `Secret` wrapper
(`from_vec`/`into_vec`), backend error mapping, and redacted
`std.Show` — then wires `Keyring.Auto` against all three
native `.Memory` stores and verifies `set`/`get`/`list`/`delete`/
`is_available`/`backend` through the real OS-dispatch adapter,
cross-checking the entry in the host store's native encoding (only
the host branch runs per build; the Windows, Linux, and macOS
branches are all in the test). The explicit `WinCred`, `LibSecret`,
and `OsxKeychain` layers get the same end-to-end treatment on every
platform, pinning each backend's encoding; a dedicated
`Keyring.WinCred` test also pins the `/`-in-account round-trip,
exact-service post-filtering against foreign targets, `Generic`-only
listing, and the case-insensitive target split. Tests deliberately never
write through a `Live` layer, so the suite is safe in real user
keyrings and headless CI.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `Backend` | enum | `WindowsCredentialManager`, `LinuxSecretService`, `MacOsKeychain`, `Memory`, `Unsupported` (Wasm); `describe()` and derived `std.Show` are secret-free |
| `KeyringError` | enum | `NotFound`, `AccessDenied`, `Unavailable`, `Locked`, `InvalidInput`, `PayloadTooLarge`, `BackendError(str)`; `describe()` and `std.Show` (delegating to it) are secret-free |
| `Entry` | struct | `service`, `account`, `label`; secret-free metadata returned by `list`; derived `std.Show` |
| `Secret` | struct | `new(bytes)`, `from_vec(bytes)` (adopting), `from_text(text)`, `as_bytes()`, `to_text()`, `len()`, `is_empty()`, `into_vec()`, `wipe()`; redacted `std.Show` (`<redacted len=N>`), never derived |
| `MAX_SECRET_BYTES` | const | 2560, the unified secret-size limit (Windows blob limit) |
| `MAX_IDENTIFIER_BYTES` | const | 1024, the unified service/account byte-length cap |
| `Keyring` | service | `is_available`, `backend`, `set`, `get`, `delete`, `list` |
| `Keyring.Auto` | layer | Host dispatch via `std.os.target()`; needs all three native stores provided |
| `Keyring.WinCred` | layer | Pins Windows Credential Manager; needs `neotales.win.cred.WinCredStore` |
| `Keyring.LibSecret` | layer | Pins Linux Secret Service; needs `neotales.linux.libsecret.SecretStore` |
| `Keyring.OsxKeychain` | layer | Pins macOS Keychain; needs `neotales.darwin.keychain.KeychainStore` |
| `Keyring.Memory` | layer | Deterministic in-memory keyring (tests only) |
| `is_available` / `backend` / `set` / `set_text` / `get` / `get_text` / `delete` / `list` / `list_accounts` | helpers | Conveniences over the provided `Keyring` layer (`list_accounts` returns distinct non-empty accounts for one service, without reading secrets) |
