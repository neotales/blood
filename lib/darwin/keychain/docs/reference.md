# neotales.darwin.keychain reference

The package wraps the macOS Security framework keychain. The macOS shim links `Security` and `CoreFoundation` and calls `SecItemAdd`, `SecItemCopyMatching`, `SecItemUpdate`, and `SecItemDelete`; Linux and Windows link a stub that reports `KeychainError.UnsupportedPlatform`.

## Interface

- Service `KeychainStore` with layers `KeychainStore.Live` (needs `Sys`) and `KeychainStore.Memory`, plus free helpers `get`, `get_text`, `set`, `set_text`, `delete`, and `list` for the generic-password class, and service methods `get(service, account, item_class)`, `set(item)`, `delete(service, account, item_class)`, `list(service_filter, item_class)`, and `is_available`.
- Native (`Sys`) functions: `set_generic`, `get_generic`, `delete_generic`, `list_generic`, `set_internet`, `get_internet`, `delete_internet`, `list_internet`, and `is_available`.
- Types: `KeychainItem` (fields `service`, `account`, `label`, `access_group`, `secret`, `item_class`; constructors `generic`, `generic_text`, `internet`, `internet_text`; methods `meta()`, `secret_text()`, `wipe()`), `KeychainItemMeta`, and `ItemClass` (`.GenericPassword`, `.InternetPassword`, with `code()` and `from_code()`).

## Platform access

Pure Blood: identity validation, item constructors, and the memory layer. OS calls: the macOS shim performs every keychain operation through the Security framework. Native reads cap the total packed payload (metadata, framing, and secret) at 16 MiB.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Generic and internet password store, read, list, and delete on macOS | Supported via `KeychainStore.Live` |
| Deterministic tests on Linux and Windows | Supported via `KeychainStore.Memory` |
| Keychain access off macOS | Not supported; fails with `KeychainError.UnsupportedPlatform` |
| Internet-item protocol, port, path, and auth-type attributes | Not exposed; items are keyed by server and account only |
| Certificates, identities, and generic keychain attributes beyond service, account, label, and access group | Not supported |

## Types and errors

- `KeychainError` variants: `UnsupportedPlatform`, `NotFound`, `DuplicateItem`, `AuthFailed`, `InteractionNotAllowed`, `InvalidInput`, and `SystemError(i32)` carrying the `OSStatus` code as a positive magnitude. The upserting `set` paths absorb `DuplicateItem` internally, so it surfaces only when an update loses a race. `describe` returns a short message.
- An item identity is the (`item_class`, `service`, `account`) triple, matched exactly and case-sensitively. A non-empty access group is stored only in the Data Protection keychain and needs the matching entitlement; it is replaced on upsert, not part of the lookup identity.

Empty service or account, or a textual field containing NUL, fails with `InvalidInput` before any native call. `Live` leaves an existing access group in place when the new item group is empty; `Memory` replaces the whole item, group included.
