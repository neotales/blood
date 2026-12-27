# neotales.linux.libsecret reference

The package talks to the freedesktop Secret Service over D-Bus. On Linux the C shim dynamically loads `libsecret-1.so.0` and calls the synchronous store, lookup, clear, and search functions. On macOS and Windows a stub shim reports `SecretError.UnsupportedPlatform`.

## Interface

- Service `SecretStore` with layers `SecretStore.Live` (needs `Sys`) and `SecretStore.Memory`, plus free helpers `set`, `set_text`, `get`, `get_text`, `delete`, `list`, and service methods `store`, `lookup`, `clear`, `search`, and `is_available`.
- Types: `Schema` (with `Schema.generic(name)` and `Schema.new(name, attribute_names)`), `Attribute` (with `Attribute.new(key, value)`), `SecretItem` (with `meta()`, `secret_text()`, and `wipe()`), and `SecretItemMeta` (collection, label, and attributes, never the secret).
- The free helpers use the generic schema, the `default` collection, and label `service/account`.

## Platform access

Pure Blood builds the generic schema and attribute lists and decodes text results. All daemon access is an OS call: the Linux shim loads libsecret at runtime and talks to GNOME Keyring or KWallet over the session bus. The `Memory` layer performs no OS calls and holds secrets in plain memory.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Store, lookup, clear, and search through a Secret Service daemon on Linux | Supported via `SecretStore.Live` when `libsecret-1.so.0` and a daemon are present |
| Deterministic tests on macOS, Windows, and headless Linux | Supported via `SecretStore.Memory` |
| Secret Service on macOS and Windows | Not supported; operations fail with `SecretError.UnsupportedPlatform` |
| Unlock prompts handled by this package | Not supported; a locked collection fails with `Locked` or `AccessDenied` instead of prompting here |

## Types and errors

- `SecretError` variants: `UnsupportedPlatform`, `LibraryUnavailable`, `DaemonUnavailable`, `NotFound`, `AccessDenied`, `InvalidAttribute`, `Locked`, and `SystemError(i32)` carrying the raw code as a positive magnitude. `SecretError.describe(err)` returns a short message.
- Empty, NUL-bearing, duplicated, or undeclared attributes fail with `InvalidAttribute`; store, lookup, and clear also require at least one attribute.

A missing session bus or daemon fails with `DaemonUnavailable`. A missing library fails with `LibraryUnavailable`. Neither error echoes secret material.
