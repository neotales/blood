# neotales.win.cred

Windows Credential Manager access for Blood: read, write, delete, and
enumerate credentials through `advapi32` (`CredReadW` / `CredWriteW` /
`CredDeleteW` / `CredEnumerateW`), with a mockable service layer so the
same code runs and is tested deterministically on Linux, macOS, and
Windows.

| Platform | Behavior |
| --- | --- |
| Windows | Native Credential Manager via `c/win_cred_win.c` (linked against `advapi32`) |
| Linux / macOS | `c/win_cred_stub.c`: `is_available()` is `false`, other native calls fail with `CredError.UnsupportedPlatform` |

## Install

This package lives at `lib/win/cred` in the `neotales/blood` workspace
(`package.blood` declares `neotales.win.cred` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/cred
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.win.cred", allow_ffi: true }
```

All symbols live in the `neotales.win.cred` namespace. Examples below are written
as a consumer in another namespace would write them.

## Wiring a store

Operations go through the `WinCredStore` service. Provide one layer at
the root (typically `main` or a test):

```blood
// Native Windows Credential Manager. On Linux/macOS this layer reports
// UnsupportedPlatform instead of touching any vault.
provide { neotales.win.cred.Sys, neotales.win.cred.WinCredStore.Live } { ... }

// Deterministic in-memory store: identical validation, limits, and
// error shapes. Use it in tests and on any platform.
provide { neotales.win.cred.WinCredStore.Memory } { ... }
```

The `Memory` layer keeps secrets in plain memory behind a mutex. It is
a test/development double — never use it to hold production secrets.

## Examples

### 1. Store and read a text secret

`set_text` stores the UTF-8 bytes of the secret as a generic
credential; `get` returns the whole `Credential`, and `secret_text()`
decodes the blob back to text.

```blood
pub fn store_key() -> str needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.set_text("myapp/api-key", "alice", "s3cr3t")?
    let cred = neotales.win.cred.get("myapp/api-key")?
    cred.secret_text() ?? ""
}
// store_key()? == "s3cr3t"
```

### 2. Raw-byte secrets and wiping

Secrets are opaque bytes up to `MAX_SECRET_BYTES` (2560, the Windows
`CRED_MAX_CREDENTIAL_BLOB_SIZE` limit). `wipe()` overwrites the bytes
with zeros and clears the blob; call it on values you own when a secret
is no longer needed.

```blood
pub fn store_blob() -> () needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.set("myapp/blob", "bob", [255u8, 0u8, 1u8])?
    let cred = neotales.win.cred.get("myapp/blob")?
    cred.wipe()
}
```

### 3. List targets without touching secrets

`list` takes a target *prefix* (a trailing `*` is honored as-is) and
returns `CredentialMeta` rows — target, user name, comment, type, and
persistence, never secret bytes.

```blood
pub fn my_targets() -> Vec<str> needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    let out: Vec<str> = []
    for meta in neotales.win.cred.list(.Some("myapp/"))? {
        out.push(meta.target_name.clone())
    }
    out
}
```

The lower-level `WinCredStore.enumerate(filter)` accepts a Credential
Manager wildcard filter (`*` matches any run of characters, matching is
ASCII case-insensitive), e.g. `.Some("myapp/*")` or `.Some("*/api-key")`;
`.None` enumerates everything visible in the session.

### 4. Remove a credential

`remove` deletes the generic credential for a target and fails with
`CredError.NotFound` when none exists (so does `get`).

```blood
pub fn drop_key() -> () needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.remove("myapp/api-key")?
}
```

### 5. Typed credentials and persistence

`CredType` and `Persist` mirror the Win32 enums. Use
`WinCredStore.read` / `.write` directly for non-generic credentials;
target names match ASCII case-insensitively and each
(target, type) pair is a distinct slot.

```blood
pub fn store_domain() -> str needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    let cred = neotales.win.cred.Credential {
        target_name: "corp/vpn",
        user_name: "alice@corp.example",
        comment: "VPN gateway",
        secret: std.bytes.of_str("hunter2"),
        cred_type: .DomainPassword,
        persist: .Enterprise,
    }
    neotales.win.cred.WinCredStore.write(cred)?
    let back = neotales.win.cred.WinCredStore.read("corp/vpn", .DomainPassword)?
    let secret = back.secret_text() ?? ""
    secret
}
```

### 6. Talk to the native surface directly

`neotales.win.cred.is_available`, `neotales.win.cred.read`, `neotales.win.cred.write`,
`neotales.win.cred.delete`, and `neotales.win.cred.enumerate` are the native operations
behind `Live`; they need `neotales.win.cred.Sys` provided. Most callers should
prefer the service helpers above.

```blood
pub fn probe() -> bool needs { neotales.win.cred.Sys } {
    neotales.win.cred.is_available()
}
```

## Errors and secret hygiene

Every failure is a `CredError` (`UnsupportedPlatform`, `NotFound`,
`AccessDenied`, `InvalidTarget`, `PayloadTooLarge`, `Locked`,
`SystemError(i32)`). Errors never contain secret bytes, target names,
or user names — `SystemError` carries only the numeric Win32 code — so
an error value is safe to log. `CredError.describe()` renders a short,
secret-free message.

Validation happens before any native call on every layer: empty or
NUL-containing targets are `InvalidTarget`, and secrets over 2560 bytes
are `PayloadTooLarge`.

Interop note: text secrets written by `set_text` are stored as raw
UTF-8 bytes. They round-trip through this package, but other tools may
store generic-credential passwords as UTF-16LE blobs; do not assume a
blob written here decodes the same way in another tool (or vice versa).

## Windows sessions: interactive logon required

The Credential Manager vault is per interactive logon session. In a
non-interactive session — notably a Windows Server reached over SSH,
where the process may run without an interactive desktop token — the
vault is locked and native calls fail (`AccessDenied`, or `Locked` for
the lock-violation/RPC-unavailable errors), and `is_available()`
reports `false` instead of crashing. To use the native store for real,
run the process in an interactive logon session (console, RDP, or a
scheduled task configured to run only when the user is logged on).
For service code that must run headless, provision `WinCredStore.Memory`
or another backend instead of `Live`.

## Testing

```sh
blood test   # cross-platform suite in src/win_cred_tests.blood
blood check
blood lint
```

The suite exercises `WinCredStore.Memory` end to end (set/get/list with
prefix filters, overwrite, delete, not-found, payload limits, wipe) and
asserts that the native surface and `Live` layer report
`UnsupportedPlatform` off Windows. On Windows, native tests only probe
`is_available()` so the suite stays safe in headless CI sessions.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `CredError` | enum | `UnsupportedPlatform`, `NotFound`, `AccessDenied`, `InvalidTarget`, `PayloadTooLarge`, `Locked`, `SystemError(i32)`; `describe()` is secret-free |
| `CredType` | enum | `Generic`, `DomainPassword`, `DomainVisiblePassword`, `GenericCertificate` |
| `Persist` | enum | `Session`, `LocalMachine`, `Enterprise` |
| `Credential` | struct | `target_name`, `user_name`, `comment`, `secret: Vec<u8>`, `cred_type`, `persist`; `generic`, `generic_text`, `secret_text()`, `wipe()`, `meta()` |
| `CredentialMeta` | struct | Secret-free metadata returned by `enumerate` / `list` |
| `MAX_SECRET_BYTES` | const | 2560 (`CRED_MAX_CREDENTIAL_BLOB_SIZE`) |
| `WinCredStore` | service | `is_available`, `read`, `write`, `delete`, `enumerate` |
| `WinCredStore.Live` | layer | Native store; needs `Sys` provided alongside |
| `WinCredStore.Memory` | layer | Deterministic in-memory store (tests only) |
| `get` / `set` / `set_text` / `remove` / `list` | helpers | Generic-credential conveniences over the provided store |
| `is_available` / `read` / `write` / `delete` / `enumerate` | native fns | Direct `Sys` surface behind `Live` |
| `Sys` | extern service | The `blood_win_cred_*` C entry points; provide at an authorized root |
