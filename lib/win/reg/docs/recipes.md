# neotales.win.reg recipes

Provide `neotales.win.reg.Sys` plus either `RegStore.Live` (native Registry) or `RegStore.Memory` (tests on any platform) at an authorized root. On Linux and macOS every live operation except `is_supported` fails with `RegError.UnsupportedPlatform`.

## Write and read back a string value

`set_value` creates the key path when missing. `get_value` fails with `NotFound` when the key or value does not exist.

```blood
pub fn title() -> neotales.win.reg.RegValue needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\MyApp", "Title", .Sz("hello"))?
    neotales.win.reg.RegStore.get_value(.Hkcu, "Software\MyApp", "Title")?
}
```

## Write each value kind

`RegValue` covers `.Sz`, `.ExpandSz` (stored verbatim), `.Dword(u32)`, `.Qword(u64)`, `.Binary(Vec<u8>)`, and `.MultiSz(Vec<str>)`. `type_code()` returns the numeric Registry type.

```blood
pub fn kinds() -> () needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.set_value(.Hklm, "Software\BloodTest", "Count", .Dword(42u32))?
    neotales.win.reg.RegStore.set_value(.Hklm, "Software\BloodTest", "Path", .ExpandSz("%PATH%"))?
    neotales.win.reg.RegStore.set_value(.Hklm, "Software\BloodTest", "Tags", .MultiSz(["a", "b"]))?
}
```

## Address the default value

Pass an empty value name to read or write the key default value.

```blood
pub fn default_value() -> neotales.win.reg.RegValue needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\MyApp", "", .Sz("fallback"))?
    neotales.win.reg.RegStore.get_value(.Hkcu, "Software\MyApp", "")?
}
```

## List subkeys and values

`list_values` returns `(name, value)` pairs. Listing a missing key on `Live` fails with `NotFound`.

```blood
pub fn browse() -> Vec<(str, neotales.win.reg.RegValue)> needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.list_values(.Hkcu, "Software\MyApp")?
}
```

## Delete a value or a tree

`delete_value` fails with `NotFound` when missing. `delete_tree` removes the subkey and its whole subtree and fails with `InvalidKey` for a hive root.

```blood
pub fn purge() -> () needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.delete_tree(.Hkcu, "Software\MyApp")?
}
```

## Pick a hive and call the native surface

`Hive` variants: `.Hklm`, `.Hkcu`, `.Hkcr`, `.Hku`, `.Hkcc`, with `index()` and `from_index()`. The free functions over `Sys` (`get_value`, `set_value`, `delete_value`, `delete_tree`, `list_subkeys`, `list_values`, `is_supported`) mirror the service methods.

```blood
pub fn native() -> bool needs { neotales.win.reg.Sys } {
    neotales.win.reg.is_supported()
}
```
