# neotales.crypto.aescbc

Single-shot PBKDF2 plus AES-CBC and encrypt-then-MAC binary envelopes, wire compatible with dn-crypto and js-crypto.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/crypto/aescbc --name neotales.crypto.aescbc
```

## What you can do

**Encrypt with authenticated metadata.** 🔐 `encrypt()` takes plaintext and metadata, draws a
fresh salt and IV from the provided `std.sys.Random` layer, pads with PKCS#7, and appends the
HMAC tag before the ciphertext. `decrypt()` returns both parts only after the MAC verifies.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let envelope: Vec<u8> = neotales.crypto.aescbc.encrypt(
        password, std.bytes.of_str("hello from blood"), std.bytes.of_str("v1:meta"),
        neotales.crypto.aescbc.EncryptOptions.dotnet_compat())?
    let opened: neotales.crypto.aescbc.DecryptedPayload = neotales.crypto.aescbc.decrypt(
        password, envelope, neotales.crypto.aescbc.OpenLimits.dotnet_strict())?
    assert std.crypto.ct_eq(opened.plaintext, std.bytes.of_str("hello from blood"))
    assert std.crypto.ct_eq(opened.metadata, std.bytes.of_str("v1:meta"))
}
```

Provide `std.sys.Random.Live` in production so every call draws a fresh salt and IV from the
operating system. `std.sys.Random.Fixed` is for deterministic tests only and must never be used
in production: it repeats the same bytes on every call, so every envelope would reuse the same
salt and IV.

**No padding oracle.** 🛡️ The HMAC runs in constant time and is verified strictly before any
decryption or unpadding, so tampered ciphertext, a tampered MAC, and a wrong password all fail
with the same `AuthFailed` error.

**Pick the profile.** ⚙️ `EncryptOptions.dotnet_compat()` writes the 1/8/32/4/4 profile at
60,000 iterations that dn-crypto and js-crypto read. The five fields are, in order: version 1,
salt size 8 bytes, key size 32 bytes, KDF hash id 4 (SHA-256), and HMAC hash id 4 (SHA-256).
`EncryptOptions.new()` hardens the salt to 32 bytes and iterations to 600,000. AES-128 and
SHA-384 or SHA-512 KDF and HMAC hashes are available through the `with_*` builders.

**Carry the envelope as base64.** 📦 `encrypt_base64()` and `decrypt_base64()` wrap the binary
format for text channels without changing the wire bytes.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let encoded: str = neotales.crypto.aescbc.encrypt_base64(
        password, std.bytes.of_str("hello from blood"), std.bytes.of_str("v1:meta"),
        neotales.crypto.aescbc.EncryptOptions.dotnet_compat())?
    let opened: neotales.crypto.aescbc.DecryptedPayload = neotales.crypto.aescbc.decrypt_base64(
        password, encoded, neotales.crypto.aescbc.OpenLimits.dotnet_strict())?
    assert std.crypto.ct_eq(opened.plaintext, std.bytes.of_str("hello from blood"))
    assert std.crypto.ct_eq(opened.metadata, std.bytes.of_str("v1:meta"))
}
```

**Read the envelope spec.** 📚 [Wire format](docs/wire-format.md) specifies every header field, the HMAC input, both profiles, and every error variant byte for byte. [Recipes](docs/recipes.md) has pasteable snippets for authenticated metadata, base64 transport, and error handling.

In-memory payloads only, bounded at 64 MiB by default with metadata bounded at 1 MiB. Prefer
`neotales.crypto.aesgcm` for new payloads. This package is pre-alpha and unaudited like the rest
of Blood crypto, so do not use it in production.

## Licence

[MIT](../../../LICENSE.md)
