# neotales.win.cred reference

The package wraps the Windows Credential Manager. On Windows the C shim links `advapi32` and calls `CredReadW`, `CredWriteW`, `CredDeleteW`, and `CredEnumerateW`; on Linux and macOS a stub links instead and reports `CredError.UnsupportedPlatform`.

## Interface

- Service `WinCredStore` with layers `WinCredStore.Live` (needs `Sys`) and `WinCredStore.Memory`, plus methods `is_available`, `read(target_name, cred_type)`, `write(cred)`, `delete(target_name, cred_type)`, and `enumerate(filter)`, and free helpers `get`, `get_text`, `set`, `set_text`, `remove`, and `list`.
- Types: `Credential` (`target_name`, `user_name`, `comment`, `secret`, `cred_type`, `persist`; constructors `generic` and `generic_text`; methods `meta()`, `secret_text()`, `wipe()`), `CredentialMeta`, `CredType` (with `code()` and `from_code()`), and `Persist` (with `code()` and `from_code()`).
- Constant: `MAX_SECRET_BYTES`, the write-time secret cap.

## Platform access

Pure Blood: target and secret validation, case-insensitive target matching, the enum mappings, and the memory layer (including its glob superset for enumeration filters). OS calls: `Live` forwards every operation to the `advapi32` shim, which needs an interactive Windows logon session for the real vault.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Generic credential read, write, enumerate, and delete on Windows | Supported via `WinCredStore.Live` |
| Domain, domain-visible, and generic-certificate credential types | Supported (typed read and write) |
| Deterministic tests on Linux and macOS | Supported via `WinCredStore.Memory` |
| Full-glob enumeration filters (`*/three`) on `Live` | Not supported; `Live` honors only a literal prefix plus trailing `*` |
| Credential Manager off Windows | Not supported; fails with `CredError.UnsupportedPlatform` |

## Types and errors

- `CredError` variants: `UnsupportedPlatform`, `NotFound`, `AccessDenied`, `InvalidTarget`, `PayloadTooLarge`, `Locked`, and `SystemError(i32)` carrying the Win32 code as a positive magnitude (local protocol failures saturate to `SystemError(2147483647)`). `describe` returns a short message.
- `CredType` values include `.Generic` (the default), `.DomainPassword`, `.DomainVisiblePassword`, and `.GenericCertificate`. `Persist` values: `.Session`, `.LocalMachine` (the default), and `.Enterprise`.

A secret over `MAX_SECRET_BYTES` (2560 bytes) fails at write time with `PayloadTooLarge`. A locked vault (for example a non-interactive SSH session) fails with `Locked`. Text helpers treat non-UTF-8 stored bytes as `None` rather than an error, matching `get_text` in the other secret packages.
