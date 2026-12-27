# neotales.linux.keyring

Stores, reads, and manages keys in the Linux kernel keyring through `add_key`, `request_key`, and `keyctl` syscalls.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/keyring --name neotales.linux.keyring
```

Add `Dep { name: "neotales.linux.keyring", allow_ffi: true }` to enable the native C shim. The shim calls the syscalls directly, so no `libkeyutils` library is needed.

## What you can do

**Store and read a key in the process keyring.** Add a `user` key, then read its payload back by serial. The native operation can be denied by container or kernel policy. 🔐

```blood
provide { neotales.linux.keyring.Sys, neotales.linux.keyring.KernelKeyring.Live } {
    let id = neotales.linux.keyring.add_key("user", "myapp/api-key", std.bytes.of_str("value"), .Process)?
    let payload = neotales.linux.keyring.read_key(id)?
    assert KernelKeyring.is_available()
}
```

**Look up, describe, and list keys.** `describe_key` returns secret-free metadata. `search_keyring` is read-only and never links the found key anywhere. 🔎

```blood
pub fn inspect() -> Vec<i32> needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    let id = neotales.linux.keyring.search_keyring("user", "myapp/api-key", .Process)?
    let meta = neotales.linux.keyring.describe_key(id)?
    assert meta.key_type == "user"
    neotales.linux.keyring.list_keyring(.Process)?
}
```

**Test on any platform with the memory layer.** `KernelKeyring.Memory` holds payloads in plain memory, so it is for tests and development only, never for production secrets.

```blood
provide { neotales.linux.keyring.KernelKeyring.Memory } {
    let id = KernelKeyring.add_key("user", "probe", std.bytes.of_str("v"), .User)?
    assert KernelKeyring.read_key(id)? == std.bytes.of_str("v")
    KernelKeyring.revoke_key(id)?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
