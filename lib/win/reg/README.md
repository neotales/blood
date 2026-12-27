# neotales.win.reg

Reads and changes Windows Registry values through a mockable service layer.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/reg --name neotales.win.reg
```

Add `Dep { name: "neotales.win.reg", allow_ffi: true }`. Native calls work on Windows; other platforms return `UnsupportedPlatform`. `delete_tree` is irreversible, so use the memory layer in tests.

## What you can do 🪟

**Read and write a value.** An empty value name addresses the key's default value.

```blood
provide { neotales.win.reg.RegStore.Memory } {
    neotales.win.reg.RegStore.set_value(.Hkcu, "Software\\MyApp", "Title", .Sz("hello"))?
    let value = neotales.win.reg.RegStore.get_value(.Hkcu, "Software\\MyApp", "Title")?
}
```

**List subkeys.** The memory layer preserves insertion order.

```blood
pub fn keys() -> Vec<str> needs { neotales.win.reg.RegStore } fails { neotales.win.reg.RegError } {
    neotales.win.reg.RegStore.list_subkeys(.Hkcu, "Software")
}
```

## Licence

[MIT](../../../LICENSE.md)
