# neotales.os.keyring reference

Namespace: `neotales.os.keyring`. Dependencies: `neotales.win.cred`, `neotales.linux.libsecret`, `neotales.darwin.keychain`, each with `allow_ffi: true` for external consumers.

## Constants

- `MAX_SECRET_BYTES = 2560` (Windows Credential Manager blob limit, the binding constraint across backends).
- `MAX_IDENTIFIER_BYTES = 1024`.

## Keyring service

Methods (also available as free helpers in this namespace that delegate to the provided layer): `is_available() -> bool`, `backend() -> Backend`, `set(service, account, secret: [u8]) fails { KeyringError }`, `get(service, account) -> Vec<u8> fails { KeyringError }`, `delete(service, account) fails { KeyringError }`, `list(service_filter: Option<str>) -> Vec<Entry> fails { KeyringError }`, plus text helpers `set_text(service, account, secret: str)` and `get_text(service, account) -> Option<str>`, and `list_accounts(service_name) -> Vec<str>`.

Layers: `Keyring.Auto` (dispatches by `std.os.target()`, needs all three native stores), `Keyring.WinCred`, `Keyring.LibSecret`, `Keyring.OsxKeychain`, `Keyring.Memory`.

`set` upserts. `get` fails with `.NotFound` when absent. `delete` fails with `.NotFound` when absent. `list` never returns secret payloads.

## Types

- `Backend`: `.WindowsCredentialManager`, `.LinuxSecretService`, `.MacOsKeychain`, `.Memory`, `.Unsupported`. `Backend.describe(backend)`.
- `Entry`: fields `service`, `account`, `label`; `Entry.new(service, account, label)`.
- `Secret`: `new(bytes)`, `from_vec(bytes)`, `from_text(text)`, `as_bytes()`, `to_text() -> Option<str>`, `len()`, `is_empty()`, `into_vec()`, `wipe()`. Showing a `Secret` prints only its byte length.
- `KeyringError`: `.NotFound`, `.AccessDenied`, `.Unavailable`, `.Locked`, `.InvalidInput`, `.PayloadTooLarge`, `.BackendError(str)`. `KeyringError.describe(err)` is secret-free and safe to log.

## Validation

Every layer checks identity and size before any backend call, so `InvalidInput` and `PayloadTooLarge` behave identically on every platform. Identifiers: 1 to 1024 bytes, no ASCII control bytes; services also exclude `/` and `*`. Secrets: at most 2560 bytes.

## Platform notes

- Windows target names are `"${service}/${account}"` with the Credential Manager matching rules of `neotales.win.cred`.
- Linux uses the Secret Service (GNOME Keyring or KWallet) through `neotales.linux.libsecret`; macOS uses Keychain generic passwords through `neotales.darwin.keychain`. Labels created by this package are `"${service}/${account}"` where the backend stores a label.
- On a target with no native store, `Keyring.Auto` reports `Backend.Unsupported` and its operations fail with `KeyringError.Unavailable`. `Keyring.Memory` still works there and reports `.Memory`.

## Not supported

- Blobs over `MAX_SECRET_BYTES` through this layer.
- Creating, unlocking, or managing keyring collections. Locked keyrings surface as `KeyringError.Locked`.
- Constant-time secret equality. Do not use `Secret` `==` for authentication decisions.
