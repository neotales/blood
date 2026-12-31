# Recipes

Pasteable Blood 0.0.29 snippets for `neotales.crypto.aesgcm`. Blood and this package are pre-alpha and unaudited; do not use them in production. The wire layout behind these calls is specified in [Wire format](wire-format.md).

## Seal and open a payload (hardened default profile)

`EncryptOptions.new()` is the hardened profile: 32-byte salt, AES-256, PBKDF2-HMAC-SHA256 at 600,000 iterations. `OpenLimits.new()` opens any envelope within the default bounds.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let envelope: Vec<u8> = neotales.crypto.aesgcm.encrypt(
        password, std.bytes.of_str("hello from blood"), neotales.crypto.aesgcm.EncryptOptions.new())?
    let recovered: Vec<u8> = neotales.crypto.aesgcm.decrypt(
        password, envelope, neotales.crypto.aesgcm.OpenLimits.new())?
    assert std.crypto.ct_eq(recovered, std.bytes.of_str("hello from blood"))
}
```

## Write the compatibility profile and pin decryption to it

`EncryptOptions.dotnet_compat()` writes the 60,000-iteration profile that dn-crypto and js-crypto read. `OpenLimits.dotnet_strict()` pins decryption to that exact profile (32-byte salt, 60,000 iterations, AES-256, SHA-256), so envelopes with other parameters are rejected before key derivation.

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

## Carry the envelope as base64

`encrypt_base64` and `decrypt_base64` wrap the same binary format for text channels. The decoded bytes are identical to the binary envelope.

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

## Customise the profile with builders

Builders return a copy with one field changed. AES-128 and PBKDF2-HMAC-SHA384 or SHA-512 are available this way. `OpenLimits.new()` accepts these envelopes; `dotnet_strict()` rejects them with `UnsupportedProfile`.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let options = neotales.crypto.aesgcm.EncryptOptions.new()
        .with_key_size(.Aes128)
        .with_kdf_hash(.Sha384)
        .with_salt_size(16u64)
    let envelope: Vec<u8> = neotales.crypto.aesgcm.encrypt(
        password, std.bytes.of_str("hello from blood"), options)?
    let recovered: Vec<u8> = neotales.crypto.aesgcm.decrypt(
        password, envelope, neotales.crypto.aesgcm.OpenLimits.new())?
    assert std.crypto.ct_eq(recovered, std.bytes.of_str("hello from blood"))
}
```

Iteration counts must stay within 60,000 to 1,000,000, salts within 8 to 64 bytes, and plaintext within `max_input_bytes` (64 MiB by default), or `encrypt` fails with `LimitExceeded` before any work.

## Inspect the header before decrypting

`parse_header` validates bounds and profile pinning without running PBKDF2. Use it to log or route envelopes before opening them.

```blood
pub fn inspect(envelope: [u8]) -> neotales.crypto.aesgcm.EnvelopeHeader fails { neotales.crypto.aesgcm.GcmError } {
    neotales.crypto.aesgcm.parse_header(envelope, neotales.crypto.aesgcm.OpenLimits.new())
}
```

The returned `EnvelopeHeader` carries `version`, `salt_size`, `key_size`, `kdf_hash`, `iterations`, and the `salt_offset`, `nonce_offset`, `tag_offset`, and `ciphertext_offset` positions.

## Handle errors by variant

Wrong passwords and tampered envelopes both fail with `AuthFailed`. Empty passwords fail with `EmptyPassword` before any other check. Use `code_str` for stable log identifiers and `describe` for human-readable text; neither embeds secret material.

```blood
test "wrong password fails with AuthFailed" {
    provide { std.sys.Random.Live } {
        let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
        let envelope: Vec<u8> = neotales.crypto.aesgcm.encrypt(
            password.clone(), std.bytes.of_str("hello from blood"), neotales.crypto.aesgcm.EncryptOptions.new())?
        let wrong: Vec<u8> = std.bytes.of_str("wrong horse battery staple")
        let err: Option<neotales.crypto.aesgcm.GcmError> = try {
            neotales.crypto.aesgcm.decrypt(wrong, envelope, neotales.crypto.aesgcm.OpenLimits.new())?
            .None
        } catch { e => .Some(e) }
        assert err == .Some(.AuthFailed)
    }
}
```

## Empty plaintext

Empty plaintext is valid. The envelope is header plus salt plus nonce plus tag (16 bytes of overhead fields plus salt, 12-byte nonce, and 16-byte tag) with zero ciphertext bytes, and it decrypts to an empty vector.

```blood
provide { std.sys.Random.Live } {
    let password: Vec<u8> = std.bytes.of_str("correct horse battery staple")
    let envelope: Vec<u8> = neotales.crypto.aesgcm.encrypt(
        password, [], neotales.crypto.aesgcm.EncryptOptions.new())?
    let recovered: Vec<u8> = neotales.crypto.aesgcm.decrypt(
        password, envelope, neotales.crypto.aesgcm.OpenLimits.new())?
    assert recovered.is_empty()
}
```

## Randomness note

Provide `std.sys.Random.Live` in production so every call draws a fresh salt and nonce from the operating system. `std.sys.Random.Fixed` is for deterministic tests only and must never be used in production: it repeats the same bytes on every call, so every envelope would reuse the same salt and nonce.
