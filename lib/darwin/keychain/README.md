# neotales.darwin.keychain

Stores and retrieves secrets through the macOS Data Protection Keychain.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/darwin/keychain --name neotales.darwin.keychain
```

## What you can do

**Store and read a text secret.** The native layer is available on macOS; other platforms return `UnsupportedPlatform`. ✨

```blood
neotales.darwin.keychain.set_text("com.myapp.api-key", "alice", "secret")?
let item = neotales.darwin.keychain.get("com.myapp.api-key", "alice")?
assert item.secret_text() == "secret"
```

Set `allow_ffi: true` on this dependency. Set `allow_ffi: true` on this dependency. `KeychainStore.Memory` is for tests and development, not production secrets.

## Licence

[MIT](../../../LICENSE.md)
