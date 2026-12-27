# neotales.linux.keyring

Reads and changes Linux kernel keyrings through native syscalls.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/keyring --name neotales.linux.keyring
```

Add `Dep { name: "neotales.linux.keyring", allow_ffi: true }` to enable the native C shim.

## What you can do

**Store and read a key in the process keyring.** The native operation can be denied by container or kernel policy. 🔐

```blood
fn store_and_read() -> Vec<u8> needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    let id = neotales.linux.keyring.KernelKeyring.add_key(
        "user", "myapp/api-key", std.bytes.of_str("value"), .Process)?
    neotales.linux.keyring.KernelKeyring.read_key(id)?
}
```

This package accesses the Linux kernel keyring, not the D-Bus Secret Service. Non-Linux systems report `Unsupported`.

## Licence

[MIT](../../../LICENSE.md)
