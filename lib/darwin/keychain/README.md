# neotales.darwin.keychain

macOS Keychain access for Blood: read, write, delete, and list items through
Security.framework (`SecItemAdd` / `SecItemCopyMatching` / `SecItemUpdate` /
`SecItemDelete`), with a mockable service layer so the same code runs and is
tested deterministically on Linux, macOS, and Windows.

| Platform | Behavior |
| --- | --- |
| macOS | Native Keychain via `c/osx_keychain_macos.c` (linked against `Security` and `CoreFoundation`); every query uses the Data Protection keychain (`kSecUseDataProtectionKeychain=true`) |
| Linux / Windows | `c/osx_keychain_stub.c`: `is_available()` is `false`, other native calls fail with `KeychainError.UnsupportedPlatform` |

## Install

This package lives at `lib/darwin/keychain` in the `neotales/blood` workspace
(`package.blood` declares `neotales.darwin.keychain` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/darwin/keychain
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.darwin.keychain", allow_ffi: true }
```

All symbols live in the `neotales.darwin.keychain` namespace. Examples below are written
as a consumer in another namespace would write them.

## Wiring a store

Operations go through the `KeychainStore` service. Provide one layer at the
root (typically `main` or a test):

```blood
// Native macOS Keychain. On Linux/Windows this layer reports
// UnsupportedPlatform instead of touching any vault.
provide { neotales.darwin.keychain.Sys, neotales.darwin.keychain.KeychainStore.Live } { ... }

// Deterministic in-memory store: identical validation and error shapes.
// Use it in tests and on any platform.
provide { neotales.darwin.keychain.KeychainStore.Memory } { ... }
```

The `Memory` layer keeps secrets in plain memory behind a mutex. It is a
test/development double — never use it to hold production secrets.

An item's identity is its (`item_class`, `service`, `account`) triple — for
internet-password items `service` is the server name. Matching is exact
(case-sensitive), mirroring `SecItem` attribute queries, and `set` upserts:
writing an existing identity replaces label and secret, and replaces the
access group when the new item carries a non-empty one (the group sits in
the `SecItemUpdate` update dictionary, not the match query). An empty
access group on a native update leaves any existing group in place; the
`Memory` layer replaces the whole item, group included. Access group is a
stored attribute, not part of the identity: `get` / `delete` / `list` do
not scope queries by it.

## Examples

### 1. Store and read a text secret

`set_text` stores the UTF-8 bytes of the secret as a generic-password item;
`get` returns the whole `KeychainItem`, and `secret_text()` decodes the blob
back to text.

```blood
pub fn store_key() -> str needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    neotales.darwin.keychain.set_text("com.myapp.api-key", "alice", "s3cr3t")?
    let item = neotales.darwin.keychain.get("com.myapp.api-key", "alice")?
    item.secret_text() ?? ""
}
// store_key()? == "s3cr3t"
```

### 2. Raw-byte secrets, labels, and wiping

Secrets are opaque bytes. One limit applies on the native read path: a
single `get`/`list` packed payload (metadata + framing + secret) is capped
at 16 MiB (`MAX_PACKED_BYTES`); a larger payload fails with
`SystemError(2147483647)` (the protocol code) rather than a
partially-read secret. `set` takes a
label; `set_text` stores label `""`. `wipe()` overwrites the bytes with
zeros and clears the blob; call it on values you own when a secret is no
longer needed. `get_text(service, account)` is the text convenience: it
returns `Option<str>` (`None` for non-UTF-8 secrets) and wipes the item
copy it read through.

```blood
pub fn store_blob() -> () needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    neotales.darwin.keychain.set("com.myapp/blob", "bob", "Blob key", [255u8, 0u8, 1u8])?
    let item = neotales.darwin.keychain.get("com.myapp/blob", "bob")?
    item.wipe()
}
```

### 3. List metadata without touching secrets

`list` takes an exact service filter (`None`, or `Some("")`, lists every
generic-password item) and returns `KeychainItemMeta` rows — service,
account, label, access group, and class, never secret bytes. The native
listing query is attributes-only (`kSecReturnAttributes`, never
`kSecReturnData`).

```blood
pub fn my_services() -> Vec<str> needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    let out: Vec<str> = []
    for meta in neotales.darwin.keychain.list(.Some("com.myapp"))? {
        out.push(meta.account.clone())
    }
    out
}
```

### 4. Remove an item

`delete` deletes the generic-password item for (service, account) and fails
with `KeychainError.NotFound` when none exists (so does `get`).

```blood
pub fn drop_key() -> () needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    neotales.darwin.keychain.delete("com.myapp.api-key", "alice")?
}
```

### 5. Internet-password items and access groups

Use `KeychainStore.get` / `.set` / `.delete` / `.list` with
`.InternetPassword` for server credentials keyed by server + account.
Protocol, port, path, security-domain, and authentication-type attributes
are not exposed and are left unset — those attributes are part of
`kSecClassInternetPassword` uniqueness in Security.framework, so several
entries (yours or other tools') may share one (`server`, `account`) pair:
a `get` returns an arbitrary one of them (the query is match-limit-one),
a `delete` removes an arbitrary one (also limited to one match), and a
`set` may add a second entry instead of updating one another tool wrote
with non-default attributes. A non-empty `access_group` on an item is
passed as `kSecAttrAccessGroup`; access groups are active only in the
Data Protection keychain, so every query this package makes sets
`kSecUseDataProtectionKeychain=true` (items in the legacy file-based
keychain are therefore not visible to this package), and macOS additionally
requires the matching keychain-access-groups entitlement; leave it `""`
unless your app has one.

```blood
pub fn store_server_login() -> str needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    let item = neotales.darwin.keychain.KeychainItem.internet_text("git.example.com", "alice", "hunter2")
    neotales.darwin.keychain.KeychainStore.set(item)?
    let back = neotales.darwin.keychain.KeychainStore.get("git.example.com", "alice", .InternetPassword)?
    back.secret_text() ?? ""
}
```

### 6. Talk to the native surface directly

`neotales.darwin.keychain.is_available`, `get_generic` / `set_generic` /
`delete_generic` / `list_generic`, and `get_internet` / `set_internet` /
`delete_internet` / `list_internet` are the native operations behind
`Live`; they need `neotales.darwin.keychain.Sys` provided. `set_generic` and
`set_internet` upsert (`SecItemAdd`, or `SecItemUpdate` when the item
already exists). Most callers should prefer the service helpers above.

```blood
pub fn probe() -> bool needs { neotales.darwin.keychain.Sys } {
    neotales.darwin.keychain.is_available()
}

pub fn read_raw() -> Vec<u8> needs { neotales.darwin.keychain.Sys } fails { neotales.darwin.keychain.KeychainError } {
    neotales.darwin.keychain.get_generic("com.myapp.api-key", "alice")?
}
```

## Errors and secret hygiene

Every failure is a `KeychainError` (`UnsupportedPlatform`, `NotFound`,
`DuplicateItem`, `AuthFailed`, `InteractionNotAllowed`, `InvalidInput`,
`SystemError(i32)`). Errors never contain secret bytes, service names,
account names, or labels — `SystemError` carries only a numeric code as a
positive magnitude (the magnitude of the raw `OSStatus` for codes with no
named variant; named codes never surface as `SystemError`, so
`errSecDuplicateItem` `-25299` is `DuplicateItem`, not
`SystemError(25299)`). Two cases share the saturated protocol code
`SystemError(2147483647)`: a raw `OSStatus` of `i32.MIN` (whose magnitude
does not fit `i32`) and local packed-buffer/protocol failures (for example
a payload over the 16 MiB cap, or a `SecItemCopyMatching` result of an
unexpected type) — so an error value is safe to log.
`KeychainError.describe()` renders a short, secret-free message, and
`std.Show` for `KeychainError` renders exactly that; `std.Show` for
`KeychainItem` is redacted (`secret: <redacted len=N>`, never the bytes).

Validation happens before any native call on every layer: empty or
NUL-containing service/account, and NUL-containing label or access group,
are `InvalidInput` — even on Linux/Windows, where the native surface would
otherwise report `UnsupportedPlatform`.

## macOS sessions: locked keychains

`is_available()` on macOS runs an attributes-only probe query for an item
that cannot exist: success or item-not-found proves the keychain query
works without touching secret data. **The package does not guarantee
non-prompting behavior:** no query sets an `LAContext` with
`interactionNotAllowed = YES` (via `kSecUseAuthenticationContext`) or
`kSecUseAuthenticationUISkip`, so in an interactive macOS session a locked
keychain or an ACL-gated item may present a SecurityAgent prompt and block
on it. In a headless/non-interactive session the same operations fail
cleanly (`InteractionNotAllowed` / `AuthFailed`) instead. Headless or
CI code that must run regardless should provision `KeychainStore.Memory`
or another backend instead of `Live`.

## Testing

```sh
blood test   # cross-platform suite in src/osx_keychain_tests.blood
blood check
blood lint
```

The suite exercises `KeychainStore.Memory` end to end (set/get/list with an
exact service filter, upsert including access-group replacement, delete,
not-found, invalid input, wipe, service/account/class isolation,
internet-password listing, case-sensitive matching, empty and multi-byte
UTF-8 secrets, `get_text`, scope isolation between layers), unit-tests the
packed-buffer parsers and `error_of` (bounds, `i32.MIN` saturation, class
mismatch, declared-trailing corruption) on every platform, checks that
redacted `std.Show` never prints secret bytes, and asserts that
`InvalidInput` validation fires before `UnsupportedPlatform` on the native
surface and `Live`. Off macOS it also asserts the native surface and `Live`
layer report `UnsupportedPlatform`. On macOS the native tests only probe
availability and tolerate real-keychain errors, so the suite stays safe in
headless CI sessions and never writes to the keychain.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `KeychainError` | enum | `UnsupportedPlatform`, `NotFound`, `DuplicateItem`, `AuthFailed`, `InteractionNotAllowed`, `InvalidInput`, `SystemError(i32)` (positive magnitude; protocol/`i32.MIN` saturation is `2147483647`); `describe()` and `std.Show` are secret-free |
| `ItemClass` | enum | `GenericPassword`, `InternetPassword`; `code()` / `from_code()`; `std.Show` |
| `KeychainItem` | struct | `service`, `account`, `label`, `access_group`, `secret: Vec<u8>`, `item_class`; `generic`, `generic_text`, `internet`, `internet_text`, `secret_text()`, `wipe()`, `meta()`; redacted `std.Show` (`<redacted len=N>`, never the bytes) |
| `KeychainItemMeta` | struct | Secret-free metadata returned by `list` / `list_generic` / `list_internet`; `std.Show` |
| `KeychainStore` | service | `is_available`, `get`, `set`, `delete`, `list` over (`item_class`, `service`, `account`) |
| `KeychainStore.Live` | layer | Native store; needs `Sys` provided alongside |
| `KeychainStore.Memory` | layer | Deterministic in-memory store (tests only) |
| `get` / `get_text` / `set` / `set_text` / `delete` / `list` | helpers | Generic-password conveniences over the provided store; availability is `KeychainStore.is_available()` |
| `is_available` / `get_generic` / `set_generic` / `delete_generic` / `list_generic` | native fns | Direct `Sys` surface behind `Live` |
| `get_internet` / `set_internet` / `delete_internet` / `list_internet` | native fns | Internet-password (`server` + `account`) native surface |
| `Sys` | extern service | The `blood_osx_keychain_*` C entry points; provide at an authorized root |
