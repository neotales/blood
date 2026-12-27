# Wire format

This page specifies the single-shot binary envelope written by `neotales.crypto.aescbc`, byte for byte. The format is wire compatible with `neotales/dn-crypto` (`Neotales.Crypto.AesCbcEncryptionProvider`) and `neotales/js-crypto` (`encryptDotNetAes256CbcHmac` / `decryptDotNetAes256CbcHmac`).

Blood and this package are pre-alpha and unaudited. Do not use them in production. Prefer `neotales.crypto.aesgcm` for new payloads. Payloads are in-memory only, bounded at 64 MiB by default, with authenticated metadata bounded at 1 MiB by default. There is no streaming variant.

## Layout

Header integers are little-endian (`u16` LE and `u32` LE). The envelope is:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 2 bytes (`u16` LE) | Format version. Only `1` (`FORMAT_VERSION`) is supported. |
| 2 | 2 bytes (`u16` LE) | Salt size in bytes. Valid range on encrypt is 8 to 64. |
| 4 | 2 bytes (`u16` LE) | Key size wire value: `16` for AES-128, `32` for AES-256. |
| 6 | 2 bytes (`u16` LE) | KDF hash identifier: 4 = SHA-256, 5 = SHA-384, 6 = SHA-512. |
| 8 | 2 bytes (`u16` LE) | HMAC hash identifier: 4 = SHA-256, 5 = SHA-384, 6 = SHA-512. |
| 10 | 4 bytes (`u32` LE) | PBKDF2 iteration count. Valid range on encrypt is 60,000 to 1,000,000. |
| 14 | 4 bytes (`u32` LE) | Authenticated metadata size in bytes. |
| 18 | `salt_size` bytes | Random salt, generated per envelope. |
| `18 + salt_size` | 16 bytes (`IV_LEN`) | Random CBC IV, generated per envelope. |
| next | `metadata_size` bytes | Authenticated metadata, stored in the clear. |
| next | digest length (32, 48, or 64) | HMAC tag over the authenticated fields. The tag precedes the ciphertext. |
| remainder | multiple of 16, at least 16 | AES-CBC ciphertext with PKCS#7 padding. Empty plaintext pads to one block. |

`HEADER_LEN` is 18. `parse_header(envelope, limits)` validates the header and returns an `EnvelopeHeader` with `version`, `salt_size`, `key_size`, `kdf_hash`, `hmac_hash`, `iterations`, `metadata_size`, `salt_offset`, `iv_offset`, `metadata_offset`, `hmac_offset`, `ciphertext_offset`, and `ciphertext_len`.

A single PBKDF2-derived key (AES-128 or AES-256 length, per the header) is reused for both AES-CBC and HMAC, for wire parity with dn-crypto and js-crypto. The HMAC input is:

```
HMAC(key, u32_be(metadata_len) || iv || metadata || ciphertext)
```

where `u32_be` is the metadata length as a big-endian 32-bit integer. The tag length equals the HMAC digest length: 32 bytes for SHA-256, 48 for SHA-384, 64 for SHA-512.

Empty plaintext is valid and pads to one 16-byte block. Empty metadata is valid. Metadata is capped at `i32::MAX` bytes on encrypt because the wire field and the HMAC prefix are signed 32-bit quantities.

## Authentication order

Decryption validates the header and limits first, derives the key, then verifies the HMAC in constant time strictly before any AES-CBC decryption or PKCS#7 unpadding. Tampered ciphertext, a tampered MAC, and a wrong password all fail with the same `AuthFailed` error, so no padding oracle is exposed. `decrypt` returns a `DecryptedPayload { plaintext, metadata }` only after the MAC verifies.

## Profiles

| Profile | Constructor | Salt | Keys and hashes | Iterations |
| --- | --- | --- | --- | --- |
| Compatibility | `EncryptOptions.dotnet_compat()` | 8 bytes (`DOTNET_COMPAT_SALT_BYTES`) | AES-256, KDF SHA-256 (id 4), HMAC SHA-256 (id 4) | 60,000 |
| Hardened (default) | `EncryptOptions.new()`, `EncryptOptions.hardened()` | 32 bytes (`HARDENED_SALT_BYTES`) | AES-256, KDF SHA-256, HMAC SHA-256 | 600,000 (`HARDENED_ITERATIONS`) |

The compatibility profile is the `1/8/32/4/4` profile at 60,000 iterations that dn-crypto and js-crypto read. Builders: `with_salt_size`, `with_key_size`, `with_kdf_hash`, `with_hmac_hash`, `with_iterations`, `with_max_input_bytes`, `with_max_metadata_bytes`. `KeySize` variants are `.Aes128` and `.Aes256`. `HashAlgorithm` variants are `.Sha256`, `.Sha384`, and `.Sha512`, with wire identifiers 4, 5, and 6.

Decrypt side policy lives in `OpenLimits`:

| Constructor | Behaviour |
| --- | --- |
| `OpenLimits.new()` | Permissive bounds: at most 64 MiB input, at most 1 MiB metadata, salt 8 to 64 bytes, iterations 60,000 to 1,000,000, AES-128 or AES-256, SHA-256, SHA-384, or SHA-512. No pinning. |
| `OpenLimits.dotnet_strict()` | Pins the compatibility profile exactly (`1/8/32/4/4` at 60,000): 8-byte salt, 60,000 iterations, AES-256, KDF SHA-256, HMAC SHA-256. |

Builders: `with_max_input_bytes`, `with_max_metadata_bytes`, `with_min_salt_bytes`, `with_max_salt_bytes`, `with_min_iterations`, `with_max_iterations`, `with_required_key_size`, `with_required_kdf_hash`, `with_required_hmac_hash`. Bounds are enforced in `parse_header` before PBKDF2 runs.

## Base64 transport

`encrypt_base64(password, plaintext, metadata, options)` returns padded standard base64 (RFC 4648 Section 4) of the binary envelope. `decrypt_base64(password, text, limits)` checks the text length against the padded bound for `limits.max_input_bytes` before decoding, then decodes strictly (`Base64Mode.Strict`) and decrypts. `encode_base64` and `decode_base64` expose the same transport encoding directly; decode failures fail with `InvalidHeader`.

`crate_version()` returns `"0.0.3"`.

## Error handling

Errors are `CbcError` values. Messages never embed password or envelope bytes.

| Variant | `code_str` | Raised by |
| --- | --- | --- |
| `InvalidHeader` | `CRYPTO_CBC_E_INVALID_HEADER` | Truncated or malformed header, negative or non-positive fields, ciphertext not block-aligned, strict base64 decode failure |
| `AuthFailed` | `CRYPTO_CBC_E_AUTH_FAILED` | HMAC verification failure, or PKCS#7 unpadding failure after a valid MAC (wrong password or tampering) |
| `LimitExceeded` | `CRYPTO_CBC_E_LIMIT_EXCEEDED` | Input, metadata, salt, or iteration bounds violated |
| `EmptyPassword` | `CRYPTO_CBC_E_EMPTY_PASSWORD` | Empty password passed to any entry point |
| `UnsupportedProfile` | `CRYPTO_CBC_E_UNSUPPORTED_PROFILE` | Unsupported version, key size, KDF hash, or HMAC hash, including values pinned by `OpenLimits` |
| `RngFailed` | `CRYPTO_CBC_E_RNG_FAILED` | Operating-system CSPRNG failure or short read during `encrypt` |

`encrypt` produces only `EmptyPassword`, `LimitExceeded`, and `RngFailed`. `decrypt` adds `InvalidHeader`, `UnsupportedProfile`, and `AuthFailed`, and never produces `RngFailed`.

## Randomness

`encrypt` needs `std.sys.Random`. Provide `std.sys.Random.Live` in production so each call draws a fresh salt and IV from the operating system. `std.sys.Random.Fixed` repeats the same bytes on every call and must never be used in production: every envelope would reuse the same salt and IV. Derived keys, salts, IVs, ciphertexts, and tags are zeroed after use on the codec side (`std.mem.volatile_zero_slice`).
