# neotales.linux.libsecret

Stores and searches secrets through the Linux Secret Service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/libsecret --name neotales.linux.libsecret
```

## What you can do

**Store and read a text secret.** `get_text` returns `None` when the stored bytes are not UTF-8. ✨

```blood
neotales.linux.libsecret.set_text("myapp/api-key", "alice", "secret")?
let value = neotales.linux.libsecret.get_text("myapp/api-key", "alice")?
assert value == .Some("secret")
```

Set `allow_ffi: true` on this dependency. Set `allow_ffi: true` on this dependency. Linux needs `libsecret-1.so.0` and a Secret Service daemon; other platforms return `UnsupportedPlatform`.

## Licence

[MIT](../../../LICENSE.md)
