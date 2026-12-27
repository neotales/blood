# Wire format

This page specifies the single-shot binary envelope written by `neotales.crypto.aesgcm`, byte for byte. The format is wire compatible with `neotales/dn-crypto` (`Neotales.Crypto.AesGcmEncryptionProvider`) and `neotales/js-crypto` (`encryptDotNetAesGcm` / `decryptDotNetAesGcm`).

Blood and this package are pre-alpha and unaudited. Do not use them in production. Payloads are in-memory only, bounded at 64 MiB by default. There is no streaming or chunked variant.

## Layout

All integers in the header are little-endian. The envelope is:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 2 bytes (`u16` LE) | Format version. Only `1` (`FORMAT_VERSION`) is supported. |
| 2 | 2 bytes (`u16` LE) | Salt size in bytes. Valid range on encrypt is 8 to 64. |
| 4 | 2 bytes (`u16` LE) | Key size wire value: `16` for AES-128, `32` for AES-256. |
| 6 | 2 bytes (`u16` LE) | KDF hash identifier: 4 = SHA-256, 5 = SHA-384, 6 = SHA-512. |
| 8 | 2 bytes (`u16` LE) | Nonce size in bytes. Only `12` (`NONCE_LEN`) is supported. |
| 10 | 2 bytes (`u16` LE) | Tag size in bytes. Only `16` (`TAG_LEN`) is supported. |
| 12 | 4 bytes (`u32` LE) | PBKDF2 iteration count. Valid range on encrypt is 60,000 to 1,000,000. |
| 16 | `salt_size` bytes | Random salt, generated per envelope. |
| `16 + salt_size` | 12 bytes | Random AES-GCM nonce, generated per envelope. |
| `16 + salt_size + 12` | 16 bytes | AES-GCM authentication tag. The tag precedes the ciphertext on the wire. |
| remainder | plaintext length | AES-GCM ciphertext. Length equals the plaintext length; zero-length plaintext is valid. |

`HEADER_LEN` is 16. `parse_header(envelope, limits)` validates the header and returns an `EnvelopeHeader` with `version`, `salt_size`, `key_size`, `kdf_hash`, `nonce_size`, `tag_size`, `iterations`, `salt_offset`, `nonce_offset`, `tag_offset`, `ciphertext_offset`, and `ciphertext_len`. Offsets are absolute byte positions in the envelope.

Key derivation: PBKDF2-HMAC with the header hash, the salt, the iteration count, and an output length equal to the key size (16 or 32 bytes). There is no associated data: the AEAD call uses an empty AAD. The tag is stored before the ciphertext, while `std.crypto.aes_gcm_seal` appends `ciphertext || tag`; the codec splits and rejoins the pieces to match the wire order.

Empty plaintext produces header plus salt plus nonce plus tag with zero ciphertext bytes.

## Profiles

| Profile | Constructor | Salt | Iterations | Key | KDF hash |
| --- | --- | --- | --- | --- | --- |
| Hardened (default) | `EncryptOptions.new()`, `EncryptOptions.hardened()` | 32 bytes (`DEFAULT_SALT_BYTES`) | 600,000 (`HARDENED_ITERATIONS`) | AES-256 | SHA-256 |
| Compatibility | `EncryptOptions.dotnet_compat()` | 32 bytes | 60,000 (`DOTNET_COMPAT_ITERATIONS`) | AES-256 | SHA-256 |

Use the `with_*` builders to change individual fields: `with_salt_size`, `with_key_size`, `with_iterations`, `with_kdf_hash`, `with_max_input_bytes`. `KeySize` variants are `.Aes128` and `.Aes256`. `HashAlgorithm` variants are `.Sha256`, `.Sha384`, and `.Sha512`, with wire identifiers 4, 5, and 6 (`HashAlgorithm.id`, `HashAlgorithm.from_id`, `HashAlgorithm.digest_len`).

Decrypt side policy lives in `OpenLimits`:

| Constructor | Behaviour |
| --- | --- |
| `OpenLimits.new()` | Permissive bounds: at most 64 MiB (`DEFAULT_MAX_INPUT_BYTES`), salt 8 to 64 bytes, iterations 60,000 to 1,000,000, AES-128 or AES-256, SHA-256, SHA-384, or SHA-512. No profile pinning. |
| `OpenLimits.dotnet_strict()` | Pins the compatibility profile exactly: 32-byte salt, 60,000 iterations, AES-256, SHA-256. |

Builders: `with_max_input_bytes`, `with_min_salt_bytes`, `with_max_salt_bytes`, `with_min_iterations`, `with_max_iterations`, `with_required_key_size`, `with_required_kdf_hash`. Bounds are enforced in `parse_header` before any PBKDF2 work runs, so a hostile envelope cannot force expensive derivation or large allocations.

## Base64 transport

`encrypt_base64(password, plaintext, options)` returns padded standard base64 (RFC 4648 Section 4) of the binary envelope. `decrypt_base64(password, text, limits)` checks the text length against the padded bound for `limits.max_input_bytes` before decoding, then decodes strictly (`Base64Mode.Strict`) and decrypts. `encode_base64` and `decode_base64` expose the same transport encoding directly. Decoding failures fail with `InvalidHeader`; oversized text fails with `LimitExceeded` without allocating the decoded bytes.

`crate_version()` returns `"0.0.3"`.

## Error handling

Errors are `GcmError` values. Messages never embed password or envelope bytes.

| Variant | `code_str` | Raised by |
| --- | --- | --- |
| `InvalidHeader` | `CRYPTO_GCM_E_INVALID_HEADER` | Truncated or malformed header, non-positive header fields, strict base64 decode failure |
| `AuthFailed` | `CRYPTO_GCM_E_AUTH_FAILED` | Tag verification failure: wrong password or tampered salt, nonce, tag, or ciphertext |
| `LimitExceeded` | `CRYPTO_GCM_E_LIMIT_EXCEEDED` | Input, salt, or iteration bounds violated, on encrypt or decrypt |
| `EmptyPassword` | `CRYPTO_GCM_E_EMPTY_PASSWORD` | Empty password passed to any entry point |
| `UnsupportedProfile` | `CRYPTO_GCM_E_UNSUPPORTED_PROFILE` | Unsupported version, key size, hash, nonce size, or tag size, including values pinned by `OpenLimits` |
| `RngFailed` | `CRYPTO_GCM_E_RNG_FAILED` | Operating-system CSPRNG failure or short read during `encrypt` |

`encrypt` produces only `EmptyPassword`, `LimitExceeded`, and `RngFailed`. `decrypt` adds `InvalidHeader`, `UnsupportedProfile`, and `AuthFailed`, and never produces `RngFailed`. Handle errors by variant with `GcmError.describe` and `GcmError.code_str` for logging.

## Randomness

`encrypt` needs `std.sys.Random`. Provide `std.sys.Random.Live` in production so each call draws a fresh salt and nonce from the operating system. `std.sys.Random.Fixed` repeats the same bytes on every call and must never be used in production: every envelope would reuse the same salt and nonce.

Derived keys, salts, nonces, and sealed buffers are zeroed after use (`std.mem.volatile_zero_slice` on the codec side).
