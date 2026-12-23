# neotales.win.reg

Windows Registry access for Blood: read, write, delete, and enumerate
values through `advapi32` (`RegOpenKeyExW` / `RegCreateKeyExW` /
`RegQueryValueExW` / `RegSetValueExW` / `RegDeleteValueW` /
`RegDeleteTreeW` / `RegEnumKeyExW` / `RegEnumValueW`), with a mockable
service layer so the same code runs and is tested deterministically on
Linux, macOS, and Windows.

| Platform | Behavior |
| --- | --- |
| Windows | Native Registry via `c/win_reg_win.c` (linked against `advapi32`) |
| Linux / macOS | `c/win_reg_stub.c`: `is_supported()` is `false`, other native calls fail with `RegError.UnsupportedPlatform` |

## Install

This package lives at `lib/win/reg` in the `neotales/blood` workspace
(`package.blood` declares `neotales.win.reg` 0.1.0). Consume it from another
Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/reg
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.win.reg", allow_ffi: true }
```

All symbols live in the `neotales.win.reg` namespace. Examples below are written
as a consumer in another namespace would write them.

## Wiring a store

Operations go through the `RegStore` service. Provide one layer at
the root (typically `main` or a test):

```blood
// Native Windows Registry. On Linux/macOS this layer reports
// UnsupportedPlatform instead of touching any key.
provide { neotales.win.reg.Sys, neotales.win.reg.RegStore.Live } { ... }

// Deterministic in-memory store: identical validation and error
// shapes. Use it in tests and on any platform.
provide { neotales.win.reg.RegStore.Memory } { ... }
```

The `Memory` layer never touches a real Registry. `set_value` creates
the key path (including parents, like `RegCreateKeyExW`), and matching
is ASCII case-insensitive with the first-stored casing preserved when
listing — mirroring Registry semantics.

## Examples

### 1. Read and write values

`RegStore.get_value(hive, subkey, name)` returns a typed `RegValue`;
`set_value` creates or replaces it. An empty `name` addresses the
key's default value.

```blood
pub fn app_title() -> str needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.set_value(.Hklm, "Software\\MyApp", "Title", .Sz("hello"))?
    let val = neotales.win.reg.RegStore.get_value(.Hklm, "Software\\MyApp", "Title")?
    match val {
        .Sz(s) => s,
        _ => "",
    }
}
// app_title()? == "hello"
```

### 2. Every value type

`RegValue` carries the six Registry types this package represents:
`Sz(str)`, `ExpandSz(str)`, `Dword(u32)`, `Qword(u64)`,
`Binary(Vec<u8>)`, and `MultiSz(Vec<str>)`. Strings are held without
their NUL terminators; `ExpandSz` contents (`%VAR%` references) are
stored verbatim, not expanded.

```blood
pub fn settings() -> () needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\\MyApp", "Count", .Dword(42u32))?
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\\MyApp", "Big", .Qword(18446744073709551615u64))?
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\\MyApp", "Blob", .Binary([0u8, 255u8]))?
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\\MyApp", "Names", .MultiSz(["one", "two"]))?
}
```

### 3. List subkeys and values

`list_subkeys` returns immediate child key names in enumeration order;
`list_values` returns `(name, value)` rows (the default value, when
present, has an empty name). Both fail with `NotFound` for a missing
key.

```blood
pub fn keys() -> Vec<str> needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.list_subkeys(.Hklm, "Software")
}
```

### 4. Delete values and trees

`delete_value` removes one value; `delete_tree` removes a key and its
whole subtree (`RegDeleteTreeW`). Deleting a hive root (`""`) is
`InvalidKey`; deleting anything missing is `NotFound`.

```blood
pub fn cleanup() -> () needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.delete_value(.Hklm, "Software\\MyApp", "Title")?
    neotales.win.reg.RegStore.delete_tree(.Hklm, "Software\\MyApp")?
}
```

### 5. Talk to the native surface directly

`neotales.win.reg.is_supported`, `get_value`, `set_value`,
`delete_value`, `delete_tree`, `list_subkeys`, and `list_values` are
the native operations behind `Live`; they need `neotales.win.reg.Sys`
provided. Most callers should prefer the `RegStore` service.

```blood
pub fn probe() -> bool needs { neotales.win.reg.Sys } {
    neotales.win.reg.is_supported()
}
```

## Errors

Every failure is a `RegError` (`UnsupportedPlatform`, `NotFound`,
`AccessDenied`, `InvalidKey`, `InvalidValue`, `TypeMismatch`,
`SystemError(i32)`). Errors never contain subkey paths, value names,
or value data — `SystemError` carries only the numeric Win32 code — so
an error value is safe to log. `RegError.describe()` renders a short,
secret-free message.

Validation happens before any native call on every layer: NUL bytes in
the subkey are `InvalidKey`; NUL bytes in a value name or in a
`Sz`/`ExpandSz`/`MultiSz` string are `InvalidValue`.

Values whose Registry type is none of the six represented kinds
(`REG_NONE`, `REG_LINK`, `REG_RESOURCE_LIST`, and so on) fail reads
and listings with `TypeMismatch` rather than being silently coerced.
Hives are `Hive.Hklm`, `.Hkcu`, `.Hkcr`, `.Hku`, and `.Hkcc`; `Hive.index()`
gives the FFI index (0–4) the shim maps back to the `HKEY_*` handles.

Handle with care: the native layer really writes to the Registry.
Writing under `HKEY_LOCAL_MACHINE` normally needs an administrator
token, and `delete_tree` is irreversible. Tests should use
`RegStore.Memory`.

## Testing

```sh
blood test lib/win/reg
blood check
blood lint lib/win/reg
```

The suite exercises `RegStore.Memory` end to end (all six value types,
case-insensitive matching, subkey/value listing, delete value/tree,
validation, layer isolation) and asserts that the native surface and
`Live` layer report `UnsupportedPlatform` off Windows. On Windows the
native tests are read-only probes (`is_supported` and a missing-value
read) so the suite never mutates a real Registry in CI.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `RegError` | enum | `UnsupportedPlatform`, `NotFound`, `AccessDenied`, `InvalidKey`, `InvalidValue`, `TypeMismatch`, `SystemError(i32)`; `describe()` is secret-free |
| `Hive` | enum | `Hklm`, `Hkcu`, `Hkcr`, `Hku`, `Hkcc`; `index()` / `from_index()` |
| `RegValue` | enum | `Sz(str)`, `ExpandSz(str)`, `Dword(u32)`, `Qword(u64)`, `Binary(Vec<u8>)`, `MultiSz(Vec<str>)`; `type_code()` |
| `RegStore` | service | `is_supported`, `get_value`, `set_value`, `delete_value`, `delete_tree`, `list_subkeys`, `list_values` |
| `RegStore.Live` | layer | Native store; needs `Sys` provided alongside |
| `RegStore.Memory` | layer | Deterministic in-memory store (tests) |
| `is_supported` / `get_value` / `set_value` / `delete_value` / `delete_tree` / `list_subkeys` / `list_values` | native fns | Direct `Sys` surface behind `Live` |
| `Sys` | extern service | The `blood_win_reg_*` C entry points; provide at an authorized root |
