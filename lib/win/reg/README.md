# neotales.win.reg

Reads, writes, lists, and deletes Windows Registry values and key trees through a mockable `RegStore` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/reg --name neotales.win.reg
```

Add `Dep { name: "neotales.win.reg", allow_ffi: true }` to enable the native C shim. On Windows the shim links `advapi32`; elsewhere it links a stub.

## What you can do

**Read and write a value.** An empty value name addresses the key default value. `set_value` creates the key path when missing. 🔐

```blood
provide { neotales.win.reg.RegStore.Memory } {
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\MyApp", "Title", .Sz("hello"))?
    let value = neotales.win.reg.RegStore.get_value(.Hkcu, "Software\MyApp", "Title")?
}
```

**List subkeys and values.** The memory layer preserves insertion order and matches paths and names ASCII case-insensitively, keeping the casing first stored. 📂

```blood
pub fn keys() -> Vec<str> needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.list_subkeys(.Hkcu, "Software")?
}
```

**Delete values and whole trees.** `delete_tree` is irreversible on `Live`, so test against the memory layer first. 🗑️

```blood
pub fn cleanup() -> () needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.delete_value(.Hkcu, "Software\MyApp", "Title")?
    neotales.win.reg.RegStore.delete_tree(.Hkcu, "Software\MyApp")?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
