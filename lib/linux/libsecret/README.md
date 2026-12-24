# neotales.linux.libsecret

Linux Secret Service / GNOME Keyring access for Blood: store, look up,
clear, and search secrets through `libsecret-1.so.0`
(`secret_password_storev_binary_sync` / `secret_password_lookupv_binary_sync`
/ `secret_password_clearv_sync`, and `secret_service_get_sync` /
`secret_service_search_sync` for search), with a mockable service layer
so the same code runs and is tested deterministically on Linux, macOS,
and Windows.

| Platform | Behavior |
| --- | --- |
| Linux | Native Secret Service via `c/libsecret_linux.c`, which `dlopen`s `libsecret-1.so.0` at runtime (linking only `-ldl`) |
| macOS / Windows | `c/libsecret_stub.c`: `is_available()` is `false`, other native calls fail with `SecretError.UnsupportedPlatform` |

## Install

This package lives at `lib/linux/libsecret` in the `neotales/blood` workspace
(`package.blood` declares `neotales.linux.libsecret` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/linux/libsecret
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.linux.libsecret", allow_ffi: true }
```

All symbols live in the `neotales.linux.libsecret` namespace. Examples below are
written as a consumer in another namespace would write them.

The Linux shim needs no `libsecret-1-dev` headers (it resolves every
symbol with `dlsym` at runtime), so the package compiles on a stock
runner; it calls the real daemon-backed API whenever `libsecret-1.so.0`
and a Secret Service daemon (GNOME Keyring, KWallet, …) are present,
and reports `LibraryUnavailable` / `DaemonUnavailable` cleanly when
they are not.

## Wiring a store

Operations go through the `SecretStore` service. Provide one layer at
the root (typically `main` or a test):

```blood
// Native Secret Service. On macOS/Windows this layer reports
// UnsupportedPlatform instead of touching any vault.
provide { neotales.linux.libsecret.Sys, neotales.linux.libsecret.SecretStore.Live } { ... }

// Deterministic in-memory store: identical validation and error
// shapes. Use it in tests and on any platform.
provide { neotales.linux.libsecret.SecretStore.Memory } { ... }
```

The `Memory` layer keeps secrets in plain memory behind a mutex. It is
a test/development double — never use it to hold production secrets.

## Examples

### 1. Store and read a text secret

`set_text` stores the UTF-8 bytes of the secret under the generic
schema (`service` + `username` attributes); `get_text` decodes them
back, returning `None` for non-UTF-8 secrets.

```blood
pub fn store_key() -> str needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.set_text("myapp/api-key", "alice", "s3cr3t")?
    neotales.linux.libsecret.get_text("myapp/api-key", "alice")? ?? ""
}
// store_key()? == "s3cr3t"
```

### 2. Raw-byte secrets and wiping

Secrets are opaque binary-safe bytes (stored through libsecret's
binary-value API as `application/octet-stream`, so NUL bytes survive).
`wipe()` on a `SecretItem` overwrites its bytes with zeros and clears
them; call it on values you own when a secret is no longer needed.

```blood
pub fn store_blob() -> () needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.set("myapp/blob", "bob", [255u8, 0u8, 1u8])?
    let item = neotales.linux.libsecret.SecretItem { secret: neotales.linux.libsecret.get("myapp/blob", "bob")? }
    assert item.secret_text() == .None
    item.wipe()
}
```

### 3. List items without touching secrets

`list` optionally filters by the `service` attribute and returns
`SecretItemMeta` rows — collection, label, and attributes, never
secret bytes.

```blood
pub fn my_labels() -> Vec<str> needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    let out: Vec<str> = []
    for meta in neotales.linux.libsecret.list(.Some("myapp/api-key"))? {
        out.push(meta.label.clone())
    }
    out
}
```

`list(.None)` lists every item stored under the generic schema visible
to the session.

### 4. Remove a secret

`delete` removes the entry for (`service`, `account`) and fails with
`SecretError.NotFound` when none exists (as does `get`). The lower-level
`SecretStore.clear` instead reports absence as a `false` return.

```blood
pub fn drop_key() -> () needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.delete("myapp/api-key", "alice")?
}
```

### 5. Explicit schemas, collections, and labels

Use `SecretStore.store` / `.lookup` / `.clear` / `.search` directly
for non-generic schemas. `Schema.generic(name)` declares the
`service`/`username` pair; `Schema.new(name, attribute_names)` declares
any other string attributes. An empty collection means the Secret
Service default collection. Looking up and clearing match by
attribute *subset* (every given pair must match), while storing
replaces the item with the same schema and attribute *set*.

```blood
pub fn store_vpn() -> str needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    let schema = neotales.linux.libsecret.Schema.new("com.example.Vpn", ["service", "username", "gateway"])
    let attributes = [
        neotales.linux.libsecret.Attribute { key: "service", value: "corp/vpn" },
        neotales.linux.libsecret.Attribute { key: "username", value: "alice" },
        neotales.linux.libsecret.Attribute { key: "gateway", value: "vpn.corp.example" },
    ]
    neotales.linux.libsecret.SecretStore.store("default", schema.clone(), "Corp VPN (alice)", attributes.clone(), std.bytes.of_str("hunter2"))?
    let metas = neotales.linux.libsecret.SecretStore.search(schema.clone(), [neotales.linux.libsecret.Attribute { key: "service", value: "corp/vpn" }])?
    let secret = neotales.linux.libsecret.SecretStore.lookup(schema, attributes)?
    std.text.from_utf8_lossy(secret)
}
```

### 6. Talk to the native surface directly

`neotales.linux.libsecret.is_available`, `neotales.linux.libsecret.store`, `neotales.linux.libsecret.lookup`,
`neotales.linux.libsecret.clear`, and `neotales.linux.libsecret.search` are the native operations
behind `Live`; they need `neotales.linux.libsecret.Sys` provided. Most callers should
prefer the service helpers above.

```blood
pub fn probe() -> bool needs { neotales.linux.libsecret.Sys } {
    neotales.linux.libsecret.is_available()
}
```

## Errors and secret hygiene

Every failure is a `SecretError` (`UnsupportedPlatform`,
`LibraryUnavailable`, `DaemonUnavailable`, `NotFound`, `AccessDenied`,
`InvalidAttribute`, `Locked`, `SystemError(i32)`). Errors never
contain secret bytes, attribute values, or labels — `SystemError`
carries only the numeric code (a positive magnitude; local protocol
failures saturate to `SystemError(2147483647)`) — so an error value is
safe to log. `SecretError.describe()` renders a short, secret-free
message, and `std.Show` for `SecretError` tracks it exactly.
`SecretItem` has a redacted `std.Show` (metadata plus
`<redacted len=N>`, never secret bytes), so items and errors can be
printed or interpolated safely; `Attribute`, `Schema`, and
`SecretItemMeta` derive `std.Show` over their metadata fields.

Validation happens before any native call on every layer (and is
re-checked in the C shim): an empty schema name, an empty or duplicate
schema attribute name, an empty or duplicate attribute key, a key the
schema does not declare (a schema declaring no attribute names
declares no keys, so every attribute fails), any NUL in a
name/key/value/label, or — for `store`/`lookup`/`clear` — an empty
attribute list (which would address every item) all fail with
`InvalidAttribute`. `search` is the one operation where an empty
attribute list is meaningful: it matches every item under the schema.

On the native layer, `lookup`/`clear`/`search` also verify each item's
`xdg:schema` attribute byte-exactly against the requested schema and
fail closed (item not found / not surfaced) on a missing or mismatched
value, so a foreign-schema item sharing the same attributes can never
be read, deleted, or listed by accident. The internal `xdg:schema`
attribute itself is not returned in search metadata, keeping `Live`
search results shaped exactly like `Memory` ones.

Interop note: text secrets written by `set_text` are stored as binary
secret values holding UTF-8 bytes. They round-trip through this
package; other tools that read the same item as a text password may
interpret the content type differently, so do not assume a secret
written here prints verbatim in every other Secret Service client
(or vice versa).

## Linux sessions: a session bus and daemon are required

The Secret Service lives behind the session D-Bus bus. The native
layer needs `DBUS_SESSION_BUS_ADDRESS` set and a daemon
(GNOME Keyring, KWallet, …) owning `org.freedesktop.secrets`;
otherwise `is_available()` reports `false` and operations fail with
`DaemonUnavailable` (or `LibraryUnavailable` when `libsecret-1.so.0`
itself is missing) instead of crashing. Headless/SSH use typically
needs something like:

```sh
dbus-run-session -- gnome-keyring-daemon --start --components=secrets
```

A locked collection surfaces as `SecretError.Locked` on lookup, store,
and clear. Search never prompts to unlock (headless-safe) and, because
it requests every collection (`SECRET_SEARCH_ALL`), it returns locked
items' metadata without failing — a locked item simply appears in
search results like any other, and reading its secret is what fails.
Lookups and stores against a locked collection may prompt through the
daemon in an interactive session, or fail `Locked`/`AccessDenied`
where prompting is impossible. Native calls are bounded by a
5-second `GCancellable` deadline: a daemon that does not answer in
time surfaces as `DaemonUnavailable` instead of hanging. For service
code that must run headless without a bus, provision
`SecretStore.Memory` or another backend instead of `Live`.

## Testing

```sh
blood test   # cross-platform suite in src/libsecret_tests.blood
blood check
blood lint
```

The suite exercises `SecretStore.Memory` end to end (store/lookup,
binary secrets, overwrite including collection changes, search
attribute filters and schema isolation, clear, not-found,
empty/invalid-attribute rejection including empty/duplicate schema
attribute names and schemas declaring no names, wipe, redacted
`std.Show`, provide-scope isolation) and covers the packed-buffer
parsers directly (`error_of` sentinel/saturation mapping, `u32le` at
`u64::MAX`, `take_field` bounds, exact-total lookup/search buffers),
then asserts that the native surface and
the `Live` layer probe safely on every platform: `UnsupportedPlatform`
off Linux, and clean unavailability errors (never a crash, never a
write) on Linux sessions without a library or daemon. Tests
deliberately never write through `Live`, so the suite is safe in real
user keyrings and headless CI.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `SecretError` | enum | `UnsupportedPlatform`, `LibraryUnavailable`, `DaemonUnavailable`, `NotFound`, `AccessDenied`, `InvalidAttribute`, `Locked`, `SystemError(i32)`; `describe()` is secret-free |
| `Attribute` | struct | `key`, `value`; `Attribute.new(key, value)` |
| `Schema` | struct | `name`, `attribute_names`; `Schema.new(name, attribute_names)`, `Schema.generic(name)` (`service` + `username`) |
| `SecretItem` | struct | `collection`, `label`, `attributes`, `secret: Vec<u8>`; `secret_text()`, `wipe()`, `meta()`; redacted `std.Show` (never prints secret bytes) |
| `SecretItemMeta` | struct | Secret-free metadata returned by `search` / `list` |
| `SecretStore` | service | `is_available`, `store`, `lookup`, `clear`, `search` |
| `SecretStore.Live` | layer | Native store; needs `Sys` provided alongside |
| `SecretStore.Memory` | layer | Deterministic in-memory store (tests and development only) |
| `set` / `set_text` / `get` / `get_text` / `delete` / `list` | helpers | Generic-schema conveniences over the provided store |
| `is_available` / `store` / `lookup` / `clear` / `search` | native fns | Direct `Sys` surface behind `Live` |
| `Sys` | extern service | The `blood_libsecret_*` C entry points; provide at an authorized root |
