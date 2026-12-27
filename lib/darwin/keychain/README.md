# neotales.darwin.keychain

Stores and retrieves generic and internet passwords in the macOS Keychain through the Security framework.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/darwin/keychain --name neotales.darwin.keychain
```

Add `Dep { name: "neotales.darwin.keychain", allow_ffi: true }` to enable the native C shim. On macOS the shim links the `Security` and `CoreFoundation` frameworks; elsewhere it links a stub.

## What you can do

**Store and read a generic password by service and account.** The free helpers cover the common case, and `get_text` returns `None` when the stored bytes are not valid UTF-8. 🔐

```blood
provide { neotales.darwin.keychain.KeychainStore.Memory } {
    neotales.darwin.keychain.set_text("com.myapp.api-key", "alice", "secret")?
    let item = neotales.darwin.keychain.get("com.myapp.api-key", "alice")?
    assert item.secret_text() == .Some("secret")
}
```

**Work with internet passwords by server and account.** Internet items are keyed by server and account in this package. Protocol, port, path, and authentication-type attributes are not exposed, so entries can share a pair. 🌐

```blood
pub fn store_server() -> () needs { neotales.darwin.keychain.Sys } fails { neotales.darwin.keychain.KeychainError } {
    let item = neotales.darwin.keychain.KeychainItem.internet("svc.example", "alice", "internet label", std.bytes.of_str("internet-secret"))
    neotales.darwin.keychain.set_internet("svc.example", "alice", "internet label", std.bytes.of_str("internet-secret"))?
}
```

**List metadata without reading secrets.** `list` returns `KeychainItemMeta` rows for one class, optionally filtered to an exact service or server. 📂

```blood
pub fn names() -> Vec<neotales.darwin.keychain.KeychainItemMeta> needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    neotales.darwin.keychain.list(.None)?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
