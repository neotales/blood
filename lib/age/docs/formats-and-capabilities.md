# Formats and capabilities

This page describes what `neotales.age` implements for the age v1 file format (`age-encryption.org/v1`). Blood is pre-alpha and its crypto is unaudited; do not use this package to protect production secrets.

## File structure

An age file is a text header followed by a binary payload, optionally ASCII-armored. The version line is `age-encryption.org/v1` (`VERSION_LINE`). Each recipient gets one stanza (`-> KIND args` followed by a base64 body line). The footer line starts with `---` and carries the header MAC. `parse_header`, `build_header`, and `verify_header_mac` operate on this structure; `MAX_HEADER_BYTES` is 2 MiB. `Stanza` and `ParsedHeader` are the exported header types.

Payload encryption is chunked: `STREAM_CHUNK_SIZE` is 64 KiB of plaintext per chunk and `STREAM_ENCRYPTED_CHUNK_SIZE` is 65,552 bytes on the wire (64 KiB plus a 16-byte tag). Each chunk uses a ChaCha20-Poly1305 construction keyed by the 16-byte file key with a per-chunk nonce derived from a counter and a final-chunk flag (`stream_chunk_nonce`). The whole-buffer helpers `encrypt_payload(file_key, plaintext)` and `decrypt_payload(file_key, payload)` implement the same framing for complete buffers.

## Recipients and identities

The high-level API works with two enums:

- `Recipient`: `.X25519(X25519Recipient)`, `.MlKem768X25519(MlKem768X25519Recipient)`, `.Scrypt { passphrase, work_factor }`, `.SshEd25519(SshEd25519Recipient)`, `.SshRsa(SshRsaRecipient)`.
- `Identity`: `.X25519(X25519Identity)`, `.MlKem768X25519(MlKem768X25519Identity)`, `.Scrypt { passphrase, max_work_factor }`, `.SshEd25519(SshEd25519Identity)`, `.SshRsa(SshRsaIdentity)`.

Both enums expose `from_str`, `describe`, and `wipe`. `Recipient.from_passphrase(passphrase, work_factor)` builds a scrypt recipient, `Recipient.is_scrypt` reports whether a recipient holds a passphrase, and `Identity.from_passphrase(passphrase)` builds a scrypt identity at the default maximum work factor. `Identity.with_max_scrypt_work_factor` returns an identity capped at a chosen maximum.

Top-level functions:

| Function | Behaviour |
| --- | --- |
| `encrypt(recipients, plaintext)` | Whole-buffer encryption in binary form. Needs `std.sys.Random`. Fails with `MixedScrypt` when a scrypt recipient is mixed with others. |
| `encrypt_armored(recipients, plaintext)` | Same, ASCII-armored. |
| `decrypt(identities, ciphertext)` | Decrypts binary or armored input; armor is detected automatically. Rejects files that mix a scrypt stanza with other stanzas. |
| `encrypt_with_passphrase(passphrase, plaintext)` | scrypt encryption at the default work factor. |
| `encrypt_with_passphrase_work_factor(passphrase, work_factor, plaintext)` | scrypt encryption at an explicit work factor. |
| `decrypt_with_passphrase(passphrase, ciphertext)` | scrypt decryption with the default maximum work factor. |
| `decrypt_with_passphrase_max_work_factor(passphrase, max_work_factor, ciphertext)` | scrypt decryption with an explicit cap. Work factors above the cap are rejected before derivation. |
| `parse_identity_file(text)` | Parses an identity file into a list of `Identity` values (including SSH identities, one per key block). |
| `parse_recipient_file(text)` | Parses a recipients file into a list of `Recipient` values. |

Errors are `AgeError` values with `describe` for secret-free text.

## X25519

`X25519Identity.generate()`, `X25519Identity.from_bytes(secret)`, `from_str` / `to_str` (Bech32 `AGE-SECRET-KEY-1...` form), `to_public()`, and `X25519Recipient.from_bytes(public)`, `from_str` / `to_str` (`age1...` form), `public_bytes()`. The stanza label is `X25519_LABEL` (`age-encryption.org/v1/X25519`). `wrap_file_key` and `unwrap_stanzas` are the per-type stanza operations. `x25519_shared_or_none` returns `None` for a non-contributory peer key.

## Post-quantum hybrid: ML-KEM-768 + X25519

`MlKem768X25519Identity` and `MlKem768X25519Recipient` implement the `mlkem768x25519` stanza using the X-Wing combiner (ML-KEM-768 plus X25519).

- Recipient strings are Bech32 with HRP `age1pq` (`age1pq1...`, produced by `to_str()`). The decoded public key is 1216 bytes (`MLKEM768X25519_PUBLIC_KEY_LEN`), the encapsulation is 1120 bytes (`MLKEM768X25519_ENCAPSULATION_LEN`), and the stanza body is 32 bytes (`MLKEM768X25519_BODY_LEN`).
- Identity strings are Bech32 with HRP `AGE-SECRET-KEY-PQ-` (`AGE-SECRET-KEY-PQ-1...`), encoding a 32-byte X-Wing seed.
- `MlKem768X25519Identity.generate()`, `from_bytes(seed)`, `from_str`, `to_str`, `to_public()` (returns the recipient), `unwrap_stanzas`, `describe`, `wipe`.
- `MlKem768X25519Recipient.from_bytes(public_key)`, `from_str`, `to_str`, `public_bytes()`, `wrap_file_key`, `describe`, `wipe`.
- The HKDF info string is `MLKEM768X25519_INFO` (`age-encryption.org/mlkem768x25519`).

`Recipient.from_str` and `Identity.from_str` accept these strings, and `encrypt` / `decrypt` handle the stanza transparently.

## scrypt passphrase recipient

Label `SCRYPT_LABEL` (`age-encryption.org/v1/scrypt`). Work factor bounds:

| Constant | Value |
| --- | --- |
| `MIN_SCRYPT_WORK_FACTOR` | 1 |
| `DEFAULT_SCRYPT_WORK_FACTOR` | 18 (used by `encrypt_with_passphrase`) |
| `DEFAULT_MAX_SCRYPT_WORK_FACTOR` | 20 (default decryption cap) |
| `MAX_SCRYPT_WORK_FACTOR` | 30 |

`validate_work_factor` checks a factor before use. `derive_scrypt_key(password, salt, work_factor)` returns 32 bytes. `wrap_scrypt_stanza` and `unwrap_scrypt_stanzas` build and open the stanza. The package scrypt (`scrypt(password, salt, log_n, r, p, dk_len)` in `scrypt.blood`, memory cap `MAX_SCRYPT_MEMORY_BYTES`) validates its parameters before deriving.

Rules:

- A file with a scrypt stanza must contain no other stanzas. `encrypt` fails with `MixedScrypt` when a scrypt recipient is combined with others, and `decrypt` rejects mixed files.
- Decryption checks the stanza work factor against the identity maximum before running scrypt, so a hostile file cannot force expensive derivation beyond the cap.
- An empty passphrase is rejected.

## SSH recipients and identities

Two stanza types are supported:

| Type | Label | Mechanism |
| --- | --- | --- |
| `ssh-ed25519` | `SSH_ED25519_LABEL` (`age-encryption.org/v1/ssh-ed25519`) | The Ed25519 key is converted to X25519 (seed hashed with SHA-512 and clamped; public key mapped from Edwards to Montgomery coordinates), then tweaked with HKDF-SHA256. The stanza carries a 4-byte SHA-256 key tag plus the ephemeral share. |
| `ssh-rsa` | `SSH_RSA_LABEL` (`age-encryption.org/v1/ssh-rsa`) | RSA-OAEP-SHA256 with that label over the 16-byte file key. Modulus must be 2048 to 16384 bits. |

Identity parsing:

- `SshEd25519Identity.from_seed(seed)`, `from_str(pem)` (unencrypted OpenSSH `openssh-key-v1` and PKCS#8 Ed25519), `to_public()`, `unwrap_stanzas`, `describe`, `wipe`.
- `SshRsaIdentity.from_components(n, e, d)`, `from_components_crt(n, e, d, p, q, dp, dq, qinv)`, `from_str(pem)` (OpenSSH, PKCS#1, and PKCS#8 RSA), `to_public()`, `unwrap_stanzas`, `describe`, `wipe`. CRT components are kept when the source provides them.
- Recipients parse from `authorized_keys` lines: `SshEd25519Recipient.from_str(line)`, `SshRsaRecipient.from_str(line)`, each with `to_str()`, `wrap_file_key`, `describe`, `wipe`.
- Helpers: `ssh_recipient_from_line(line)`, `ssh_identity_from_pem(pem)`, `ssh_identity_from_encrypted_pem(pem, passphrase)`, `ed25519_seed_to_x25519(seed)`, `ed25519_public_to_x25519(public_key)`.

Encrypted OpenSSH private keys are supported through `ssh_identity_from_encrypted_pem` for `aes256-ctr`, `aes256-cbc`, and `aes256-gcm@openssh.com` ciphers under the bcrypt KDF. The bcrypt round count is capped at `DEFAULT_MAX_BCRYPT_ROUNDS` (4096); keys naming more rounds are rejected with `LimitExceeded` before any KDF work.

`parse_identity_file` returns `Identity` values for SSH keys found in the file, one per key block, so a mixed identity file can decrypt any of its stanzas.

## Streaming encryption and decryption

`StreamEncryptor` and `StreamDecryptor` process one chunk at a time:

- `StreamEncryptor.new(file_key, nonce)`, `encrypt_chunk(chunk, is_final, out)`, `is_finished()`, `nonce()`, `wipe()`.
- `StreamDecryptor.new(file_key, nonce)`, `decrypt_chunk(chunk, is_final, out)`, `is_finished()`, `nonce()`, `wipe()`.

Non-final chunks must be exactly `STREAM_CHUNK_SIZE` (65,536) bytes of plaintext (65,552 encrypted). The final chunk may be shorter, including empty, but an empty final chunk after a non-empty chunk is rejected on decrypt. Construction validates the 16-byte file key and 16-byte nonce. Calling `encrypt_chunk` after finish fails.

The whole-buffer payload helpers (`encrypt_payload`, `decrypt_payload`) use the same framing and are cross-compatible with the streaming types.

## ASCII armor

Armor uses the PEM-style envelope `-----BEGIN AGE ENCRYPTED FILE-----` / `-----END AGE ENCRYPTED FILE-----` (`ARMOR_BEGIN`, `ARMOR_END`) with 64-character base64 lines.

| Function or type | Behaviour |
| --- | --- |
| `armor_encode(binary)` | Whole-buffer armor encoding. Always emits the full framed text. |
| `armor_decode(text)`, `armor_decode_bytes(bytes)` | Whole-buffer decoding. Rejects trailing junk, missing end line, short lines before the end, and unpadded final lines. |
| `starts_with_armor(bytes)` | Cheap prefix check used for auto-detection in `decrypt`. |
| `ArmorEncoder.new()`, `encode_chunk(chunk, out)`, `finish(out)` | Streaming encoder. Accepts chunks of any size and emits framed lines. |
| `ArmorDecoder.new()`, `decode_chunk(chunk, is_final, out)` | Streaming decoder. Fails on malformed input, including a truncated final chunk. |

`decrypt` accepts armored input directly, with LF or CRLF line endings.

## Bech32 keys

`bech32_encode(hrp, bytes)` and `bech32_decode(text)` implement the BIP-0173 encoding used for X25519 and post-quantum keys. Callers enforce the exact HRP and case for each key type; there is no generic acceptance of other HRPs.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| age v1 binary files (`encrypt`, `decrypt`) | Plugin recipients and identities |
| X25519 stanzas (`age1...` recipients) | age v1 X25519 recipients in mixed case or with non-standard HRPs |
| `mlkem768x25519` hybrid stanzas (`age1pq1...` recipients) | ML-KEM parameter sets other than ML-KEM-768 in the hybrid stanza |
| scrypt passphrase stanzas with work-factor bounds and decryption caps | Mixing a scrypt stanza with other stanzas (rejected by design) |
| `ssh-ed25519` stanzas from authorized_keys lines and converted X25519 | ecdsa-sha2-nistp256/384/521 SSH stanza types |
| `ssh-rsa` stanzas (RSA-OAEP-SHA256) | Other SSH key types as age recipients |
| Unencrypted OpenSSH, PKCS#8, and PKCS#1 private keys | Age secret keys in plugin formats |
| Encrypted OpenSSH keys (`aes256-ctr`, `aes256-cbc`, `aes256-gcm@openssh.com`, bcrypt KDF capped at 4096 rounds) | Encrypted OpenSSH keys with rounds above the cap |
| Streaming payload chunking at 64 KiB (`StreamEncryptor` / `StreamDecryptor`) | Streaming whole-file encryption (header construction is whole-buffer via `encrypt`) |
| ASCII armor, whole-buffer and streaming (`ArmorEncoder` / `ArmorDecoder`) | |

## Randomness and wiping

`encrypt`, `encrypt_armored`, the passphrase variants, `wrap_file_key` methods, identity and recipient `generate` methods, and `encrypt_payload` need `std.sys.Random`. Provide `std.sys.Random.Live` in production. `std.sys.Random.Fixed` is for deterministic tests only.

Identities and recipients expose `wipe()` (the scrypt passphrase bytes are included) and `describe()` returns secret-free text. Call `wipe()` when finished with a key. The temporary payload copy in identity parsing is wiped on every exit path.
