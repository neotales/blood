# neotales.win.reg reference

The package wraps the Windows Registry. On Windows the C shim links `advapi32` and calls `RegOpenKeyExW`, `RegCreateKeyExW`, `RegQueryValueExW`, `RegSetValueExW`, `RegDeleteValueW`, `RegDeleteTreeW`, `RegEnumKeyExW`, and `RegEnumValueW`; on Linux and macOS a stub links instead and reports `RegError.UnsupportedPlatform`.

## Interface

- Service `RegStore` with layers `RegStore.Live` (needs `Sys`) and `RegStore.Memory`, plus methods `is_supported`, `get_value(hive, subkey, name)`, `set_value(hive, subkey, name, val)`, `delete_value(hive, subkey, name)`, `delete_tree(hive, subkey)`, `list_subkeys(hive, subkey)`, and `list_values(hive, subkey)`.
- Native free functions over `Sys` with the same names and shapes. `set_value` creates the key path when missing; an empty value name is the default value.
- Types: `Hive` (`.Hklm`, `.Hkcu`, `.Hkcr`, `.Hku`, `.Hkcc`; `index()` and `from_index()`) and `RegValue` (`.Sz`, `.ExpandSz`, `.Dword`, `.Qword`, `.Binary`, `.MultiSz`; `type_code()`).

## Platform access

Pure Blood: path and value validation, ASCII case-insensitive matching (first-stored casing is listed back), insertion order, and the memory layer. OS calls: `Live` forwards every operation to the `advapi32` shim. Stored value types outside the represented set fail with `TypeMismatch` rather than being guessed at.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Value read, write, and delete under all five hives on Windows | Supported via `RegStore.Live` |
| Subkey listing, value listing, and tree deletion on Windows | Supported via `RegStore.Live` |
| Deterministic tests on Linux and macOS | Supported via `RegStore.Memory` |
| Registry access off Windows | Not supported; fails with `RegError.UnsupportedPlatform` |
| Unrepresented Registry types (for example `REG_NONE` or `REG_LINK`) | Not supported; reads fail with `TypeMismatch` |

## Types and errors

- `RegError` variants: `UnsupportedPlatform`, `NotFound`, `AccessDenied`, `InvalidKey`, `InvalidValue`, `TypeMismatch`, and `SystemError(i32)` carrying the Win32 code as a positive magnitude (local protocol failures saturate to `SystemError(2147483647)`). `describe` returns a short message.
- Represented types: `REG_SZ`, `REG_EXPAND_SZ`, `REG_DWORD`, `REG_QWORD`, `REG_BINARY`, and `REG_MULTI_SZ`. `REG_MULTI_SZ` is held as a list and double-NUL terminated on disk.

An empty subkey where a key is required, or a subkey path containing NUL, fails with `InvalidKey`. A NUL inside a string value, or a `MultiSz` entry containing NUL, fails with `InvalidValue`. Deleting a hive root fails with `InvalidKey`.
