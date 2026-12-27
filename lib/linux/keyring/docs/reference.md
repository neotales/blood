# neotales.linux.keyring reference

The package wraps the Linux kernel key-retention service. A per-OS C shim compiles on Linux, macOS, and Windows: on Linux `c/keyring.c` invokes `SYS_add_key`, `SYS_request_key`, and `SYS_keyctl` directly, and on macOS and Windows the same file reports `-ENOSYS`, which the Blood side maps to `KeyringError.Unsupported`.

## Interface

- Service `KernelKeyring` with layers `KernelKeyring.Live` (needs `Sys`) and `KernelKeyring.Memory`, plus free forwarding helpers `add_key`, `request_key`, `read_key`, `update_key`, `unlink_key`, `revoke_key`, `invalidate_key`, `set_timeout`, `describe_key`, `list_keyring`, `search_keyring`, and `is_available`.
- `KeyringSpec` variants: `.Thread` (-1), `.Process` (-2), `.Session` (-3), `.User` (-4), `.UserSession` (-5), and `.Id(i32)` for an existing keyring by serial. Use `KeyringSpec.raw(spec)` for the numeric value, and the `KEY_SPEC_*` constants for the named specs.
- `KeyDescription` fields: `key_type`, `uid`, `gid`, `perm`, and `description`. Parse a raw kernel describe string with `parse_key_description(raw)`.

## Platform access

Pure Blood handles validation and `parse_key_description`. Everything else is an OS syscall via the C shim: key creation, lookup, read, update, revoke, invalidate, timeout, describe, list, and search. The `Memory` layer performs no syscalls and holds payloads in plain memory.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Linux kernel keyring via syscalls (add, request, read, update, unlink, revoke, invalidate, timeout, describe, list, search) | Supported via `KernelKeyring.Live` |
| Deterministic tests on macOS, Windows, and Linux | Supported via `KernelKeyring.Memory` |
| D-Bus Secret Service storage | Not supported here; use `neotales.linux.libsecret` |
| Kernel keyring on macOS and Windows | Not supported; operations fail with `KeyringError.Unsupported` |
| Request-key callout upcall | Not supported; `request_key` fails with `NotFound` when no key exists |

## Types and errors

- `KeyringError` variants: `Unsupported`, `NotFound`, `AccessDenied`, `Revoked`, `Expired`, `QuotaExceeded`, `InvalidArgument`, and `Syscall(i32)` carrying the raw errno. `KeyringError.describe(err)` returns a short message.
- Payloads are `[u8]` byte slices on write and `Vec<u8>` on read. Serials are `i32`.

Empty key types, empty or NUL-bearing type or description strings, and malformed describe strings fail with `InvalidArgument` before any syscall.
