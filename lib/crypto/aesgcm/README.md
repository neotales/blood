# neotales.crypto.aesgcm

Single-shot PBKDF2 plus AES-GCM binary envelopes, wire compatible with dn-crypto and js-crypto.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/crypto/aesgcm --name neotales.crypto.aesgcm
```

## What you can do

**Seal a payload in one call.** 🔐 `encrypt()` draws a fresh salt and nonce from the provided
`std.sys.Random` layer and writes the 16-byte header, salt, nonce, tag, then ciphertext.
`decrypt()` validates the header and limits before any PBKDF2 work runs.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let envelope: Vec<u8> = neotales.crypto.aesgcm.encrypt(
        password, std.bytes.of_str("hello from blood"), neotales.crypto.aesgcm.EncryptOptions.dotnet_compat())?
    let recovered: Vec<u8> = neotales.crypto.aesgcm.decrypt(
        password, envelope, neotales.crypto.aesgcm.OpenLimits.dotnet_strict())?
    assert std.crypto.ct_eq(recovered, std.bytes.of_str("hello from blood"))
}
```

Provide `std.sys.Random.Live` in production so every call draws a fresh salt and nonce from the
operating system. `std.sys.Random.Fixed` is for deterministic tests only and must never be used
in production: it repeats the same bytes on every call, so every envelope would reuse the same
salt and nonce.

**Write the hardened profile by default.** 🛡️ `EncryptOptions.new()` uses 600,000 PBKDF2
iterations. `EncryptOptions.dotnet_compat()` writes the 60,000-iteration profile that
dn-crypto and js-crypto read, and `OpenLimits.dotnet_strict()` pins decryption to it.
AES-128 and PBKDF2-HMAC-SHA384 or SHA-512 are available through the `with_*` builders.

**Carry the envelope as base64.** 📦 `encrypt_base64()` and `decrypt_base64()` wrap the binary
format for text channels without changing the wire bytes.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let encoded: str = neotales.crypto.aesgcm.encrypt_base64(
        password, std.bytes.of_str("hello from blood"), neotales.crypto.aesgcm.EncryptOptions.dotnet_compat())?
    let recovered: Vec<u8> = neotales.crypto.aesgcm.decrypt_base64(
        password, encoded, neotales.crypto.aesgcm.OpenLimits.dotnet_strict())?
    assert std.crypto.ct_eq(recovered, std.bytes.of_str("hello from blood"))
}
```

**Read the envelope spec.** 📚 [Wire format](docs/wire-format.md) specifies every header field, profile, and error variant byte for byte. [Recipes](docs/recipes.md) has pasteable snippets for the hardened and compatibility profiles, base64 transport, and error handling.

In-memory payloads only, bounded at 64 MiB by default. This package is pre-alpha and unaudited
like the rest of Blood crypto, so do not use it in production.

## Licence

[MIT](../../../LICENSE.md)
