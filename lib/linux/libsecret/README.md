# neotales.linux.libsecret

Stores, looks up, searches, and clears secrets through the Linux Secret Service (GNOME Keyring or KWallet).

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/libsecret --name neotales.linux.libsecret
```

Add `Dep { name: "neotales.linux.libsecret", allow_ffi: true }` to enable the native C shim. On Linux the shim loads `libsecret-1.so.0` with `dlopen` at runtime, so no `libsecret-1-dev` headers are needed at build time.

## What you can do

**Store and read a text secret.** `get_text` returns `None` when the stored bytes are not valid UTF-8. The free helpers work over whichever `SecretStore` layer you provide. 🔐

```blood
provide { neotales.linux.libsecret.SecretStore.Memory } {
    neotales.linux.libsecret.set_text("myapp/api-key", "alice", "secret")?
    let value = neotales.linux.libsecret.get_text("myapp/api-key", "alice")?
    assert value == .Some("secret")
}
```

**Store binary secrets and wipe copies.** Secrets are byte blobs. `SecretItem.wipe` zeroes a held copy, and `get_text` wipes its intermediate buffer on every exit path. 🔎

```blood
pub fn blob() -> () needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.set("blob/demo", "one", [255u8, 0u8, 1u8])?
    let bytes = neotales.linux.libsecret.get("blob/demo", "one")?
}
```

**List metadata without reading secrets.** `list` and `search` return `SecretItemMeta` only, never payloads. Pass `.None` to list every visible generic item. 📂

```blood
pub fn names() -> Vec<neotales.linux.libsecret.SecretItemMeta> needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.list(.Some("myapp/api-key"))?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
