# Algorithms in neotales.crypto

This page lists what `lib/crypto/src/` actually implements in Blood 0.0.28. Every row names the exported type or function in `neotales.crypto`. If a primitive is not listed here, this package does not provide it.

Blood and this package are pre-alpha and unaudited. Do not use them in production. See [Security and hygiene](security-and-hygiene.md) for the constant-time boundaries.

## Symmetric ciphers

| Primitive | API | Notes |
| --- | --- | --- |
| AES-128 block | `Aes128.new`, `encrypt_block`, `decrypt_block`, `wipe`, `is_wiped` | 16-byte key and block only. |
| AES-256 block | `Aes256.new`, `encrypt_block`, `decrypt_block`, `wipe`, `is_wiped` | 32-byte key and block only. |
| AES-128-CBC | `aes128_cbc_encrypt`, `aes128_cbc_decrypt` | PKCS#7 padding. No integrity on its own. |
| AES-256-CBC | `aes256_cbc_encrypt`, `aes256_cbc_decrypt` | PKCS#7 padding. No integrity on its own. |
| AES-128-CTR | `aes128_ctr_apply` | Same function encrypts and decrypts. No integrity. |
| AES-256-CTR | `aes256_ctr_apply` | Same function encrypts and decrypts. No integrity. |
| AES-KW (RFC 3394) | `aes128_kw_wrap` / `aes128_kw_unwrap`, `aes192_kw_wrap` / `aes192_kw_unwrap`, `aes256_kw_wrap` / `aes256_kw_unwrap` | Key wrapping for multiples of 8 bytes, at least two blocks. Unwrap verifies the IV in constant time. |
| AES-KWP (RFC 5649) | `aes128_kwp_wrap` / `aes128_kwp_unwrap`, `aes192_kwp_wrap` / `aes192_kwp_unwrap`, `aes256_kwp_wrap` / `aes256_kwp_unwrap` | Key wrapping for any non-empty plaintext length. Unwrap verifies the AIV in constant time. |
| Blowfish block | `Blowfish.new`, `encrypt_block`, `decrypt_block`, `wipe`, `is_wiped` | 8-byte blocks. Provided for legacy data, not for new designs. |

There is no `Aes192` block type and no AES-192 CBC or CTR helper. The 192-bit size exists only for AES-KW and AES-KWP.

## Hashing based key derivation and extendable output

| Primitive | API | Notes |
| --- | --- | --- |
| PBKDF2-HMAC-SHA256 | `pbkdf2_hmac_sha256(password, salt, iterations, dk_len)` | Returns the requested length. |
| PBKDF2-HMAC-SHA384 | `pbkdf2_hmac_sha384(password, salt, iterations, dk_len)` | Returns the requested length. |
| PBKDF2-HMAC-SHA512 | `pbkdf2_hmac_sha512(password, salt, iterations, dk_len)` | Returns the requested length. |
| scrypt (RFC 7914) | `ScryptParams.new(log_n, r, p)`, `scrypt(password, salt, params, out_len)` | Parameters are validated by `ScryptParams.new`. |
| scrypt with memory cap | `ScryptParams.new_with_max_memory(log_n, r, p, max_memory_bytes)`, `scrypt_with_max_memory(password, salt, params, dk_len, max_memory_bytes)` | Fails when the parameters need more than the cap. |
| bcrypt_pbkdf | `bcrypt_pbkdf(password, salt, rounds, out_len)` | The OpenBSD bcrypt password-based key derivation function. |
| SHAKE128 | `Shake128.new`, `update`, `finalize`, `squeeze`, `squeeze_vec`, `fork`, `wipe`; one-shot `shake128(data, out_len)` | Streaming sponge with `requires` guards against use after wipe or during squeezing. |
| SHAKE256 | `Shake256.new`, `update`, `finalize`, `squeeze`, `squeeze_vec`, `fork`, `wipe`; one-shot `shake256(data, out_len)` | Streaming sponge with `requires` guards against use after wipe or during squeezing. |

Hash functions and HMAC themselves come from `std.crypto` (for example `std.crypto.sha256`, `std.crypto.HmacSha256`), not from this package.

## Password generation

| API | Notes |
| --- | --- |
| `SecretGenerator.new()`, `SecretGenerator.defaults()` | Chainable builder. `new()` starts with an empty charset and no validator; `defaults()` is `new().add_defaults().with_default_validator()`. |
| `SecretGenerator.add(chars)`, `add_char(cp)`, `add_defaults()`, `exclude_ambiguous()`, `with_default_validator()`, `without_validator()` | Builders consume and return the generator. `add` appends deduplicated Unicode scalars in first-occurrence order; `add_char` ignores surrogates and values above U+10FFFF; `add_defaults` adds upper, lower, digits, and special-safe; `exclude_ambiguous` drops `l`, `I`, `1`, `O`, `0`. The `chars` field is private (so callers cannot push invalid scalars past `add_char`); `charset()` and `charset_len()` inspect the result, and `use_default_validator` is public. |
| `SecretGenerator.generate(length)`, `generate_bytes(length)`, `generate_validated(length, validator)` | Every draw uses `random_uniform_u64` (strict rejection sampling, no modulo bias) and rejected candidates are volatile-zeroized. `generate` enforces the default validator when enabled (length >= 8 plus lower-case, upper-case, digit, and special; a length below 8 fails fast with `PolicyUnsatisfiable`); `generate_validated` redraws until the caller's validator accepts, capped at `SECRET_GENERATOR_MAX_ATTEMPTS` (1024) attempts before failing `PolicyUnsatisfiable`. `generate_bytes` returns the UTF-8 bytes and does not apply the validator. Lengths `0` and `> 4096` fail `InvalidLength`; an empty charset fails `EmptyCharset`. |
| Character-set constants | `CHARSET_UPPER`, `CHARSET_LOWER`, `CHARSET_DIGITS`, `CHARSET_HYPHEN`, `CHARSET_UNDERSCORE`, `CHARSET_BRACKETS`, `CHARSET_SPECIAL_SAFE`, `CHARSET_SPECIAL`, `CHARSET_SPACE`. |
| `PasswordPolicy` builders | `with_length`, `with_lower`, `with_upper`, `with_digits`, `with_symbols`, `with_exclude_ambiguous`, `with_require_each_class` return modified copies; `PasswordPolicy.generate()` delegates to `generate_password_with_policy`. |

## Password hashing

`PasswordHasher` is a general-purpose password hasher emitting PHC / modular-crypt strings. It draws a fresh salt per hash, derives with the configured algorithm, and compares in constant time with `std.crypto.ct_eq`; salt and derived buffers are volatile-zeroized. Encoded inputs longer than `MAX_PASSWORD_HASH_BYTES` (512) fail with `ParameterLimitExceeded` before parsing.

| Algorithm (`PasswordHashAlgorithm`) | Preset | Encoded form |
| --- | --- | --- |
| `Argon2id` (default) | `PasswordHasher.default()` / `argon2id()`: `m=19456 KiB, t=2, p=1` (OWASP), 16-byte salt, 32-byte hash, via `std.crypto.argon2id` | `$argon2id$v=19$m=19456,t=2,p=1$<b64_nopad_salt>$<b64_nopad_hash>` |
| `Scrypt` | `PasswordHasher.scrypt()`: `ln=15, r=8, p=1` (RFC 7914 / OWASP), via this package's `scrypt` with a 512 MiB estimated-peak memory cap (`max_scrypt_memory_bytes: 536870912`, the `ScryptParams.new` default); parameters over the cap fail with `ParameterLimitExceeded` before deriving | `$scrypt$ln=15,r=8,p=1$<salt>$<hash>` |
| `Pbkdf2Sha256` | `PasswordHasher.pbkdf2_sha256()`: 600,000 iterations | `$pbkdf2-sha256$i=600000$<salt>$<hash>` |
| `Pbkdf2Sha384` | `PasswordHasher.pbkdf2_sha384()`: 400,000 iterations | `$pbkdf2-sha384$i=400000$<salt>$<hash>` |
| `Pbkdf2Sha512` | `PasswordHasher.pbkdf2_sha512()`: 210,000 iterations | `$pbkdf2-sha512$i=210000$<salt>$<hash>` |
| `Bcrypt` | `PasswordHasher.bcrypt()`: cost 12, `$2b$` generation | `$2b$12$<22-char salt><31-char hash>` (60 chars) over this package's EksBlowfish |

Operations: `hash` / `hash_str` (need `std.sys.Random`), `verify` / `verify_str`, `verify_status` / `verify_status_str` (return `VerifyStatus.Valid`, `.ValidNeedsRehash`, or `.Invalid`), and `needs_rehash`. Fluent builders: `with_algorithm`, `with_argon2_params`, `with_scrypt_params`, `with_pbkdf2_iterations`, `with_bcrypt_cost`, `with_salt_len`, `with_hash_len`, `with_verify_limits(limits: VerifyLimits)` (`VerifyLimits.default()` plus field overrides); `fast_for_tests()` is a low-cost Argon2id (`m=4096, t=1, p=1`) for unit tests only. Verification follows the stored algorithm and parameters, but only after they pass the hasher's caps (`max_argon2_memory_kib: 262144`, `max_argon2_iterations: 100`, `max_argon2_parallelism: 16`, `max_scrypt_ln: 20`, `max_scrypt_r: 32`, `max_scrypt_p: 16`, `max_scrypt_memory_bytes: 536870912`, `max_pbkdf2_iterations: 2000000`, `max_bcrypt_cost: 16`); stored parameters above a cap fail with `ParameterLimitExceeded` before any derivation, intrinsically invalid parameters (zero iterations, Argon2 memory below `8 * parallelism`, bcrypt cost outside `4..=31`) fail with `InvalidParams`, malformed strings (including leading zeros in numeric parameters and non-canonical bcrypt encodings) with `InvalidFormat`, and unknown algorithms (including Argon2 versions other than 19) with `UnsupportedAlgorithm`.

bcrypt details: the key is `password || 0x00` per the OpenBSD `$2b$` spec, passwords over 72 bytes fail with `PasswordTooLong` (exactly 72 bytes is accepted), and passwords containing an embedded `0x00` byte fail with `InvalidParams` in both hashing (before any salt is drawn) and verification — matching OpenBSD/libcrypt and Python `bcrypt`, which treat the password as NUL-terminated key material. Derivation is EksBlowfish setup plus `2^cost` alternating expansions and 64 ECB encryptions of `OrpheanBeholderScryDoubt` truncated to 23 bytes, encoded with the bcrypt base64 alphabet (`./A-Za-z0-9`); both the salt and hash segments are decoded and validated during parsing (including zero unused trailing bits in partial groups), so garbage or non-canonical hash segments fail with `InvalidFormat` before any `2^cost` derivation, and verification compares the raw decoded 23-byte hash in constant time. Generation always emits `$2b$` with a fresh 16-byte salt; verification accepts `$2a$`, `$2b$`, and `$2y$` (legacy variants report `ValidNeedsRehash` under a `$2b$` policy). The implementation matches the published Openwall/OpenBSD test vectors (for example password `""` at `$2a$06$DCq7YPn5Rq63x1Lad4cll.TV4S6ytwfsfvkgY8jIucDrjc8deX1s.`).

## Elliptic curves: ECDSA and ECDH

| Curve | API | Notes |
| --- | --- | --- |
| P-256 | `P256SecretKey.generate`, `from_bytes`, `to_bytes`, `public_key`, `sign`, `sign_prehash`, `diffie_hellman`, `wipe`, `is_wiped`; `P256PublicKey.verify`, `verify_prehash`, `from_sec1_bytes`, `to_sec1_compressed`, `to_sec1_uncompressed`; `P256Signature.from_bytes`, `to_bytes` | ECDSA with deterministic RFC 6979 nonces. `diffie_hellman` returns 32 bytes. |
| P-384 | `P384SecretKey`, `P384PublicKey`, `P384Signature` with the same method set | Digest and signature sizes are 48 and 96 bytes. `diffie_hellman` returns 48 bytes. |
| P-521 | `P521SecretKey`, `P521PublicKey`, `P521Signature` with the same method set | Digest and signature sizes are 64 and 132 bytes. `diffie_hellman` returns 66 bytes. |

Supporting types are also exported: field elements `Fe256`, `Fe384`, `Fe521`, scalars `Sc256`, `Sc384`, `Sc521`, curve constants such as `P256_P`, `P256_N`, `P256_GX`, `P256_GY`, and the RFC 6979 drivers `Rfc6979_256`, `Rfc6979_384`, `Rfc6979_521`. `BigUint` is exported for big-integer arithmetic used by RSA.

## RSA

| Operation | API | Notes |
| --- | --- | --- |
| Key generation | `RsaPrivateKey.generate(bits)` | Only 2048, 3072, or 4096 bits, with public exponent 65537. |
| Key import | `RsaPrivateKey.from_crt_components(n, e, d, p, q, dp, dq, qinv)`, `RsaPublicKey.from_components(n_be, e_be)` | Components are minimal big-endian bytes. |
| Sign (PKCS#1 v1.5) | `RsaPrivateKey.sign_pkcs1v15_sha256`, `sign_pkcs1v15_sha384`, `sign_pkcs1v15_sha512` | Hashes the message internally. |
| Sign (PSS) | `RsaPrivateKey.sign_pss_sha256` | Needs `std.sys.Random` for the salt. |
| Verify | `RsaPublicKey.verify_pkcs1v15_sha256`, `verify_pkcs1v15_sha384`, `verify_pkcs1v15_sha512`, `verify_pss_sha256` | Returns `bool`. |

Component accessors (`n_bytes`, `e_bytes`, `d_bytes`, `p_bytes`, `q_bytes`, `dp_bytes`, `dq_bytes`, `qinv_bytes`) and `bit_len` / `byte_len` are exported. Keys are wiped with `wipe()` and checked with `is_wiped()`.

## Post-quantum key establishment: ML-KEM and X-Wing

| Primitive | API | Notes |
| --- | --- | --- |
| ML-KEM-512, ML-KEM-768, ML-KEM-1024 (FIPS 203) | `MlKemParam.MlKem512`, `.MlKem768`, `.MlKem1024`; `MlKemKeypair.generate(param)`, `from_seed(param, d, z)`; `MlKemEncapsulationKey.encapsulate`, `encapsulate_deterministic`, `from_bytes`, `to_bytes`; `MlKemDecapsulationKey.decapsulate`, `from_bytes`, `to_bytes`; `MlKemSharedSecret.ct_eq`, `to_bytes`, `from_bytes`, `wipe` | `MlKemParam` also exposes `k`, `eta1`, `eta2`, `du`, `dv`, `ek_len`, `dk_len`, and `ct_len`. |
| X-Wing (ML-KEM-768 + X25519) | `xwing_generate_keypair()`, `xwing_public_key(seed)`, `xwing_encapsulate(pk)`, `xwing_encapsulate_deterministic(pk, eseed)`, `xwing_decapsulate(sk, ct)`, `xwing_expand_decapsulation_key(sk)` | Seed is 32 bytes, public key 1216 bytes, ciphertext 1120 bytes, shared secret 32 bytes. Constants `XWING_SEED_LEN`, `XWING_PUBLIC_KEY_LEN`, `XWING_CIPHERTEXT_LEN`, `XWING_SHARED_SECRET_LEN` are exported. |

## Post-quantum signatures: ML-DSA

| Parameter set | API | Notes |
| --- | --- | --- |
| ML-DSA-44, ML-DSA-65, ML-DSA-87 | `MlDsaLevel.MlDsa44`, `.MlDsa65`, `.MlDsa87`; `MlDsaSigningKey.generate(level)`, `from_seed(level, seed)`, `from_bytes(level, bytes)`, `to_bytes`, `seed`, `verifying_key`, `sign`, `sign_with_context`, `wipe`; `MlDsaVerifyingKey.from_bytes`, `to_bytes`, `verify`, `verify_with_context` | `sign` returns the signature directly. `sign_with_context` and `verify_with_context` take an explicit context string. |

## Hybrid public key encryption: HPKE

HPKE is implemented in base mode only (RFC 9180). The exported suites are:

| Choice | Values | IANA identifier |
| --- | --- | --- |
| KEM (`HpkeKem`) | `DhkemX25519HkdfSha256` | `0x0020` |
| KEM (`HpkeKem`) | `XWing` | `0x647a` |
| KDF (`HpkeKdf`) | `HkdfSha256` | `0x0001` |
| AEAD (`HpkeAead`) | `Aes256Gcm` | `0x0002` |
| AEAD (`HpkeAead`) | `ChaCha20Poly1305` | `0x0003` |
| AEAD (`HpkeAead`) | `ExportOnly` | `0xffff` (export only, no seal or open) |

| Operation | API | Notes |
| --- | --- | --- |
| Key derivation | `hpke_derive_keypair(kem, ikm)` | Returns `(secret_key, public_key)` as byte vectors. |
| One-shot seal | `hpke_seal_base(kem, kdf, aead, pk_r, info, aad, pt)`, deterministic variant `hpke_seal_base_deterministic(..., deterministic, ...)` | Returns `(encapsulated_key, ciphertext)`. |
| One-shot open | `hpke_open_base(kem, kdf, aead, enc, sk_r, info, aad, ct)` | Fails on authentication error. |
| Streaming contexts | `hpke_setup_base_s(kem, kdf, aead, pk_r, info)` returns `(enc, HpkeSenderContext)`; `hpke_setup_base_r(kem, kdf, aead, enc, sk_r, info)` returns `HpkeReceiverContext`; contexts expose `seal` / `open`, `export`, `seq`, `wipe`, `is_wiped` | Deterministic sender setup is `hpke_setup_base_s_deterministic`. Sequence numbers advance on each message. |

## Secret sharing and one-time passwords

| Primitive | API | Notes |
| --- | --- | --- |
| Shamir secret sharing over GF(256) | `shamir_split(secret, threshold, total)`, `shamir_split_with_coeffs(secret, threshold, total, coeffs)`, `shamir_combine(shares)`; `ShamirShare` with `index`, `threshold`, `total`, `data`, `wipe`, `is_wiped` | The field is GF(256) with the AES polynomial `0x11b`. The arithmetic is constant-time. Shares carry their parameters, so `shamir_combine` needs only a list of shares. |
| HOTP (RFC 4226) | `hotp(secret, counter, digits, alg)` | `alg` is `OtpAlgorithm.Sha1`, `.Sha256`, or `.Sha512`. Digits are 6 to 8. |
| TOTP (RFC 6238) | `totp_at(secret, unix_secs, period, digits, alg)`, `verify_totp_at(secret, code, unix_secs, period, digits, alg, skew_steps)` | `totp_at` returns `TotpCode { code, remaining_secs }`. Skew is capped at `TOTP_MAX_SKEW_STEPS` (10). |
| `otpauth://` URIs | `OtpAuthUri.parse`, `OtpAuthUri.format`, `wipe`, `is_wiped` | `OtpAuthUri` fields: `kind` (`OtpKind.Totp` or `.Hotp`), `label`, `issuer`, `secret`, `algorithm`, `digits`, `period`, `counter`. Period defaults to 30 and counter to 0. |

## Supported vs not yet supported

| Supported in this package | Not yet supported in this package |
| --- | --- |
| AES-128 and AES-256 block, CBC (PKCS#7), and CTR | AES-192 block type, CBC, or CTR (192-bit exists only for AES-KW and AES-KWP) |
| AES-KW and AES-KWP for 128, 192, and 256-bit keys | Authenticated envelope formats (use `neotales.crypto.aesgcm` or `neotales.crypto.aescbc`) |
| PBKDF2-HMAC-SHA256, SHA384, and SHA512; password hashing (Argon2id, scrypt, PBKDF2, bcrypt `$2b$`) via `PasswordHasher`; secret generation via `SecretGenerator` | Argon2 as a standalone general-purpose KDF (Argon2id is exposed through `PasswordHasher` and `std.crypto`) |
| scrypt with and without an explicit memory cap | Ed25519 and X25519 primitives as standalone types in this package (Ed25519 keys appear through `neotales.x509` and `neotales.age`) |
| bcrypt_pbkdf | HPKE auth mode and PSK mode (base mode only) |
| SHAKE128 and SHAKE256, streaming and one-shot | HPKE with HKDF-SHA384 or HKDF-SHA512, and HPKE KEMs other than `DhkemX25519HkdfSha256` and `XWing` |
| ECDSA and ECDH on P-256, P-384, and P-521 with RFC 6979 nonces | RSA-PSS with SHA384 or SHA512 (only `sign_pss_sha256` and `verify_pss_sha256` exist) |
| RSA sign and verify with PKCS#1 v1.5 (SHA256, SHA384, SHA512) and PSS-SHA256 | RSA encryption operations (this package signs and verifies with RSA) |
| ML-KEM-512, ML-KEM-768, and ML-KEM-1024 | ML-KEM parameter sets beyond the three FIPS 203 sets |
| X-Wing hybrid KEM (ML-KEM-768 + X25519) | |
| ML-DSA-44, ML-DSA-65, and ML-DSA-87, with optional context | |
| HPKE base mode with HkdfSha256 and Aes256Gcm, ChaCha20Poly1305, or ExportOnly | |
| Shamir secret sharing over GF(256) | |
| HOTP, TOTP, and `otpauth://` URI parsing and formatting | |
| Blowfish block encryption (legacy data) | |
