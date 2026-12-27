# Recipes

Pasteable Blood 0.0.25 snippets for `neotales.crypto.aescbc`. Blood and this package are pre-alpha and unaudited; do not use them in production. Prefer `neotales.crypto.aesgcm` for new payloads. The wire layout behind these calls is specified in [Wire format](wire-format.md).

## Encrypt with authenticated metadata

`encrypt()` takes plaintext and metadata, draws a fresh salt and IV from the provided `std.sys.Random` layer, pads with PKCS#7, and appends the HMAC tag before the ciphertext. `decrypt()` returns both parts only after the MAC verifies. Metadata is authenticated but stored in the clear.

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

Provide `std.sys.Random.Live` in production so every call draws a fresh salt and IV from the operating system. `std.sys.Random.Fixed` is for deterministic tests only and must never be used in production: it repeats the same bytes on every call, so every envelope would reuse the same salt and IV.

## Write the hardened profile

`EncryptOptions.new()` (also `EncryptOptions.hardened()`) writes a 32-byte salt at 600,000 iterations. `OpenLimits.new()` opens any envelope within the default bounds. Use `OpenLimits.dotnet_strict()` only for the compatibility profile below.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let envelope: Vec<u8> = neotales.crypto.aescbc.encrypt(
        password, std.bytes.of_str("hello from blood"), std.bytes.of_str("v1:meta"),
        neotales.crypto.aescbc.EncryptOptions.new())?
    let opened: neotales.crypto.aescbc.DecryptedPayload = neotales.crypto.aescbc.decrypt(
        password, envelope, neotales.crypto.aescbc.OpenLimits.new())?
    assert std.crypto.ct_eq(opened.plaintext, std.bytes.of_str("hello from blood"))
    assert std.crypto.ct_eq(opened.metadata, std.bytes.of_str("v1:meta"))
}
```

## Carry the envelope as base64

`encrypt_base64()` and `decrypt_base64()` wrap the binary format for text channels without changing the wire bytes.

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

## Customise the profile with builders

Builders return a copy with one field changed. AES-128 and SHA-384 or SHA-512 KDF and HMAC hashes are available this way. Note that a single PBKDF2-derived key is reused for both AES-CBC and HMAC, for wire parity.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let options = neotales.crypto.aescbc.EncryptOptions.new()
        .with_key_size(.Aes128)
        .with_kdf_hash(.Sha512)
        .with_hmac_hash(.Sha512)
        .with_salt_size(16u64)
    let envelope: Vec<u8> = neotales.crypto.aescbc.encrypt(
        password, std.bytes.of_str("hello from blood"), std.bytes.of_str("v1:meta"), options)?
    let opened: neotales.crypto.aescbc.DecryptedPayload = neotales.crypto.aescbc.decrypt(
        password, envelope, neotales.crypto.aescbc.OpenLimits.new())?
    assert std.crypto.ct_eq(opened.plaintext, std.bytes.of_str("hello from blood"))
}
```

Iteration counts must stay within 60,000 to 1,000,000, salts within 8 to 64 bytes, plaintext within `max_input_bytes` (64 MiB by default), and metadata within `max_metadata_bytes` (1 MiB by default), or `encrypt` fails with `LimitExceeded`.

## Empty plaintext and empty metadata

Both are valid. Empty plaintext pads to one 16-byte block. Empty metadata authenticates as a zero-length field.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let envelope: Vec<u8> = neotales.crypto.aescbc.encrypt(
        password, [], [],
        neotales.crypto.aescbc.EncryptOptions.new())?
    let opened: neotales.crypto.aescbc.DecryptedPayload = neotales.crypto.aescbc.decrypt(
        password, envelope, neotales.crypto.aescbc.OpenLimits.new())?
    assert opened.plaintext.is_empty() && opened.metadata.is_empty()
}
```

## Handle errors by variant

The HMAC runs in constant time and is verified strictly before any decryption or unpadding, so tampered ciphertext, a tampered MAC, and a wrong password all fail with the same `AuthFailed` error. `CbcError.code_str` gives stable log identifiers and `CbcError.describe` gives secret-free text.

```blood
test "wrong password fails with AuthFailed" {
    provide { std.sys.Random.Live } {
        let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
        let envelope: Vec<u8> = neotales.crypto.aescbc.encrypt(
            password.clone(), std.bytes.of_str("hello from blood"), std.bytes.of_str("v1:meta"),
            neotales.crypto.aescbc.EncryptOptions.new())?
        let wrong: Vec<u8> = std.bytes.of_str("wrong horse battery staple")
        let err: Option<neotales.crypto.aescbc.CbcError> = try {
            neotales.crypto.aescbc.decrypt(wrong, envelope, neotales.crypto.aescbc.OpenLimits.new())?
            .None
        } catch { e => .Some(e) }
        assert err == .Some(.AuthFailed)
    }
}
```

## Inspect the header before decrypting

`parse_header` validates bounds and profile pinning without running PBKDF2.

```blood
pub fn inspect(envelope: [u8]) -> neotales.crypto.aescbc.EnvelopeHeader fails { neotales.crypto.aescbc.CbcError } {
    neotales.crypto.aescbc.parse_header(envelope, neotales.crypto.aescbc.OpenLimits.new())
}
```

The returned `EnvelopeHeader` carries `version`, `salt_size`, `key_size`, `kdf_hash`, `hmac_hash`, `iterations`, `metadata_size`, and the `salt_offset`, `iv_offset`, `metadata_offset`, `hmac_offset`, and `ciphertext_offset` positions.

## Bounds

In-memory payloads only, bounded at 64 MiB by default with metadata bounded at 1 MiB. Tighten or loosen the bounds with `with_max_input_bytes` on `EncryptOptions` and `OpenLimits` when your deployment needs different limits. This package is pre-alpha and unaudited like the rest of Blood crypto, so do not use it in production.
