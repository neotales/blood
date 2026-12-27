# Format and capabilities

This page describes the KeePass KDBX support in `neotales.keepass`. Blood and its crypto are pre-alpha and unaudited. Do not use this package to protect production credentials.

## KDBX versions

| Version | Constant | Support |
| --- | --- | --- |
| KDBX 3.0 | `VERSION_30` (`0x00030000`) | Read and written through the KDBX 3 path |
| KDBX 3.1 | `VERSION_31` (`0x00030001`) | Read and written through the KDBX 3 path |
| KDBX 4.0 | `VERSION_40` (`0x00040000`) | Read and written (default write version) |
| KDBX 4.1 | `VERSION_41` (`0x00040001`) | Read and written when `WriteOptions.version` is `VERSION_41` |

The file signature is `SIGNATURE_1` (`0x9AA2D903`) followed by `SIGNATURE_2` (`0xB54BFB67`). The version word follows. On write, only `VERSION_40` and `VERSION_41` in `WriteOptions.version` are honored; any other value falls back to `VERSION_40` so a saved file always reopens. KDBX 3 output goes through `save_kdbx3_bytes` and friends instead.

## Opening and saving

| Operation | API |
| --- | --- |
| Open from bytes | `KeePassDb.open_bytes(bytes, creds)`, `open_bytes_with_limits(bytes, creds, limits)` |
| Open from file | `KeePassDb.open_file(path, creds)`, `open_file_with_limits(path, creds, limits)` (needs `std.sys.Fs`) |
| Save to bytes | `KeePassDb.save_bytes(db, creds)`, `save_bytes_with_options(db, creds, opts)`, `save_bytes_with_options_and_limits(db, creds, opts, limits)` (needs `std.sys.Random`) |
| Save to file | `KeePassDb.save_file(db, path, creds)`, `save_file_with_options(db, path, creds, opts)` (needs `std.sys.Random`, `std.sys.Fs`) |
| Save as KDBX 3 | `KeePassDb.save_kdbx3_bytes(db, creds)`, `save_kdbx3_bytes_with_options(db, creds, opts)` |

`WriteOptions.default()` (alias `WriteOptions.new()`) writes KDBX 4.0 with AES-256-CBC outer cipher, Argon2id (64 MiB, 3 iterations, 2 lanes), ChaCha20 inner stream, and gzip compression. `WriteOptions.for_tests()` uses deliberately cheap parameters (256 KiB Argon2, 1 iteration, 100 AES-KDF rounds, no compression) and must never be used for real vaults.

`verify_kdbx3_header_hash(header_bytes, expected_b64)` checks a KDBX 3.1 `<Meta><HeaderHash>` value: base64 SHA-256 of the outer header bytes, compared in constant time.

## Credentials

`Credentials` combines up to three components: password, key file, and challenge-response. Constructors:

| Constructor | Meaning |
| --- | --- |
| `Credentials.from_password(password)` | Password only. Empty password fails. |
| `Credentials.from_keyfile(keyfile)` | Key file only. |
| `Credentials.from_keyfile_bytes(data)` | Key file parsed from raw bytes. |
| `Credentials.from_password_and_keyfile(password, keyfile)` | Both components. |
| `Credentials.from_password_and_keyfile_bytes(password, data)` | Both components, key file from raw bytes. |
| `Credentials.with_password(password)` | Password-only credentials (builder form). |
| `Credentials.with_keyfile(keyfile)` | Key-file-only credentials (builder form). |
| `Credentials.with_challenge_response(response)` | Challenge-response-only credentials. The response must be 32 bytes. |

Mutators `set_password` and `set_challenge_response` replace a component in place (wiping the previous value). Predicates: `has_password`, `has_keyfile`, `has_challenge_response`. `composite_key()` returns the 32-byte composite key: `SHA256(SHA256(password) || challenge_response || keyfile_bytes)` over whichever components are present, in that order. `describe()` never includes secret material. `wipe()` zeroes password, key file, and challenge-response material in place.

`KeyFile` parses key files with `KeyFile.parse(data)` (raw 32-byte key, hex, base64, and XML key file forms as handled by the parser), builds from a raw key with `KeyFile.from_raw(key)`, and exposes `key_component()`, `describe()`, and `wipe()`.

Challenge-response: attach a 32-byte response with `Credentials.with_challenge_response(response)` or `Credentials.set_challenge_response(mut creds, response)`. The response contributes to the composite key, so opening a vault with the wrong response fails like a wrong password. The responding device itself (for example a YubiKey HMAC-SHA1 challenge) is outside this package: callers obtain the 32-byte response and hand it in.

## Key derivation

Three KDF families (`KdfKind`, `KdfParams`, `derive_transformed_key(composite, kdf, limits)`):

| KDF | Parameters |
| --- | --- |
| Argon2d | `KdfParams.Argon2d { salt, secret, associated_data, parallelism, memory_kib, iterations, version }` |
| Argon2id | `KdfParams.Argon2id { ... }` with the same layout |
| AES-KDF | `KdfParams.AesKdf { seed, rounds }`: the 32-byte seed is the AES-256 key, applied `rounds` times |

Argon2 version `0x13` (19) is what current files use and what this package writes. Version `0x10` is parsed but rejected at derivation time because the platform primitive implements only `0x13`. KDF parameter dictionaries round-trip through `kdf_params_to_bytes` / `kdf_params_from_bytes` (VariantDictionary form), and `validate_kdf_limits(kdf, limits)` enforces `Limits` before derivation so hostile files cannot force unbounded work. UUID helpers `aes_kdf_uuid()`, `argon2d_uuid()`, and `argon2id_uuid()` return the KDBX 4 KDF identifiers.

## Ciphers and compression

| Layer | Choices |
| --- | --- |
| Outer cipher (`OuterCipher`) | `.Aes256Cbc` (UUID `31C1F2E6-BF71-4350-BE58-05216AFC5AFF`, PKCS#7 padding) and `.ChaCha20` (UUID `D6038A2B-8B6F-4CB5-A524-339A31DBB59A`, RFC 8439, 12-byte nonce, counter 0) |
| Inner stream cipher (`InnerStreamCipher`) | `.Salsa20` (stream id 2) and `.ChaCha20` (stream id 3). `.None` exists only as a low-level identity transform: the file layer rejects it on open and refuses to write it. |
| Compression (`Compression`) | `.None` (header value 0) and `.Gzip` (header value 1) |

Outer helpers: `outer_encrypt(cipher, key, iv, plaintext)`, `outer_decrypt(cipher, key, iv, ciphertext)`, `OuterCipher.from_uuid`, `uuid_bytes`. Inner stream helpers: `InnerStream.new(cipher, key)`, `transform(data)`, `advance(count)`, `wipe`, and `inner_xor(cipher, key, data)` for one-shot use; `salsa20_block(key, nonce, counter)` is exported for the Salsa20 construction.

Key material helpers: `master_key(master_seed, transformed)`, `hmac_key(master_seed, transformed)`, `block_hmac_key(base, block_index)`, `header_hmac_tag(base, header_bytes)`, `block_tag(base, index, block)`. On the wire, KDBX 4 payloads are HMAC-block streams (`encode_hmac_blocks` / `decode_hmac_blocks`) and KDBX 3 payloads are hashed blocks (`encode_hashed_blocks` / `decode_hashed_blocks`), each followed by the compression layer (`compress_payload` / `decompress_payload`).

## Database model

`KeePassDb { meta, root, binaries, public_custom_data, deleted_objects }` with `KeePassDb.new()` for an empty database. `Group { uuid, name, notes, icon_id, times, tags, groups, entries, custom_icon_uuid, is_expanded, ... }` with `Group.new(name)`. `Entry` carries `uuid`, `icon_id`, colors, `override_url`, `fields`, `tags`, `times`, `attachments`, `history`, `custom_icon_uuid`, `auto_type`, and the quality-check flag.

Entry helpers: `Entry.new()`, `Entry.with_title(title)`, field accessors `title`, `username`, `password`, `url`, `notes`, `field_value(key)`, `get_field(key)`, `custom_data_value(key)`, mutators `set_title`, `set_username`, `set_password`, `set_url`, `set_notes`, `set_field(key, value, protected)`, `set_custom_data`, `remove_field`, `estimated_size`, `describe`. `Field.plain(key, value)` and `Field.protected_field(key, value)` build fields; `Field.is_sensitive` and `field_key_is_sensitive` classify well-known sensitive keys. `Uuid` supports `generate()` (needs `std.sys.Random`), `from_bytes`, `from_hex`, `from_base64`, `to_bytes`, `to_hex`, `to_base64`, `to_dashed`, `is_zero`, `zero`. `Times`, `Meta`, `MemoryProtection`, `Attachment`, `BinaryAttachment`, `CustomDataItem`, `CustomIcon`, `DeletedObject`, `AutoType`, and `AutoTypeAssociation` complete the model.

## Paths, search, history, and merge

Paths are group/title strings joined with `/`, matched case-insensitively (`path_eq_ignore_case`):

| Operation | API |
| --- | --- |
| Create group (idempotent) | `create_group(mut db, path)` |
| Set entry at path | `set_entry(mut db, path, entry)` |
| Find entry | `find_entry_by_path(db, path)`, `get_entry_by_path(db, path)` (fails when absent), `find_entry_by_uuid`, `get_entry_by_uuid`, `find_entry_path_by_uuid` |
| Find group | `find_group_by_path`, `get_group_by_path`, `find_group_by_uuid` |
| List entries | `list_entries(db, prefix)` returns matching paths |
| Delete entry | `delete_entry(mut db, path)` returns whether an entry was removed |
| Search | `search_entries(db, query)` (skips protected values), `search_entries_including_protected(db, query)`, and the methods `KeePassDb.search_entries` / `search_entries_including_protected` |
| History | `Entry.push_history(mut e, snapshot, max_items, max_size)`, `Entry.prune_history(mut e, max_items, max_size)`, `KeePassDb.push_history(mut db, path, snapshot)`, `KeePassDb.prune_history(mut db, path)`, plus free-function `push_history` / `prune_history` |
| Merge | `KeePassDb.merge_from(mut db, other)` returns whether anything changed |

Search matches entry text including titles, usernames, URLs, and notes. The plain variant does not search protected field values; use the `including_protected` variant when protected values must be searchable. An empty query returns every entry.

History snapshots are full `Entry` values. `push_history` appends a snapshot and prunes to the item and size caps. `merge_from` merges another database into this one by UUID, preferring newer entries, and reports whether the database changed.

## One-time passwords

OTP support covers both the `otpauth://` URI form and the KeePass field conventions.

| Entry point | Behaviour |
| --- | --- |
| `parse_otp_uri(uri)` / `OtpUri.parse(uri)` | Parses an `otpauth://` URI into `OtpUri { kind, label, issuer, secret, algorithm, digits, period, counter }`-style fields. Rejects malformed URIs: wrong scheme, empty secret, duplicate parameters, issuer mismatch between label and query, `period` on HOTP, `counter` on TOTP, digits outside 6 to 8. |
| `OtpUri.generate_code(uri, unix_time)` | HOTP uses `counter`; TOTP uses the time step. |
| `OtpUri.to_uri_string(uri)`, `OtpUri.describe(uri)` | Serializes back; `describe` never includes the secret. |
| `hotp(secret, counter, digits, algo)`, `totp(secret, unix_time, period, digits, algo)`, `verify_totp(secret, code, unix_time, period, digits, algo, skew_steps)` | Direct code computation delegated to `neotales.crypto`. `OtpAlgorithm` is `.Sha1`, `.Sha256`, or `.Sha512`; `OtpKind` is `.Hotp` or `.Totp`. |
| `otp_secret_from_base32(secret)`, `otp_secret_to_base32(secret)`, `otp_percent_encode(text)` | Base32 secret codec (padding optional on decode, whitespace and hyphens tolerated) and URI percent-encoding. |
| `Entry.otp_uri(e)`, `Entry.otp_code_at(e, unix_time)`, `Entry.totp_code_at(e, unix_time)`, `Entry.try_otp_code_at(e, unix_time)`, `entry_otp_code_at(e, unix_time)` | Derives an `OtpUri` from entry fields and generates codes from it. |

Field conventions read from entries:

- KeePassXC style: an `otp` field holding an `otpauth://` URI.
- KeePass 2.x time-based: `TimeOtp-Secret-Base32`, `TimeOtp-Period`, `TimeOtp-Length`, `TimeOtp-Algorithm` (accepts spellings such as `SHA1`, `HMAC-SHA-256`, `hmac-sha-512`, with surrounding whitespace and case tolerated).
- KeePass 2.x counter-based: `HmacOtp-Secret-Base32`, `HmacOtp-Counter`, `HmacOtp-Length`, and the algorithm field.

Plain entries without any of these fields return `None` from `otp_uri` and are not OTP entries.

## Limits

`Limits.default()` and `Limits.strict()` bound hostile inputs: document sizes, block counts, KDF parameters, XML depth, and similar. `Limits.validate(limits)` checks a limits value itself. Open with `open_bytes_with_limits` / `open_file_with_limits` when untrusted files are in scope. The XML layer (`parse_xml_document_with_limits`, `parse_database_xml`, `serialize_database_xml`) and the VariantDictionary layer (`MAX_VARIANT_DICTIONARY_ITEMS`) enforce their own caps through the same `Limits` value.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| KDBX 3.0 and 3.1 read and write | KDBX 2 databases |
| KDBX 4.0 read and write; KDBX 4.1 read and write on request | Writing a 4.1 file unless `WriteOptions.version` is set to `VERSION_41` |
| Argon2d and Argon2id (version 0x13) key derivation | Argon2 version 0x10 derivation (parsed, then rejected) |
| AES-KDF key derivation | Other KDF families |
| AES-256-CBC and ChaCha20 outer ciphers | Twofish and other legacy outer ciphers |
| Salsa20 and ChaCha20 inner streams | Writing or opening `.None` inner stream databases |
| Gzip and no compression | Other compression algorithms |
| Password, key file, and challenge-response credentials combined in the composite key | Performing a hardware challenge-response exchange inside this package (callers supply the 32-byte response) |
| Entries, groups, attachments, custom icons, custom data, auto-type data, deleted objects, history | |
| Path lookup, search (with and without protected values), history pruning, and merge by UUID | |
| KeePassXC `otp` URI fields and KeePass 2.x `TimeOtp-*` / `HmacOtp-*` fields | |

## Randomness and wiping

Saving needs `std.sys.Random` (fresh master seed, KDF salt, IVs, and UUIDs). Provide `std.sys.Random.Live` in production. `Credentials.wipe()`, `KeyFile.wipe()`, `InnerStream.wipe()`, and `Entry` field handling keep secret material out of `describe` output. Call `wipe()` on credentials when finished.
