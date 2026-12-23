# neotales.crypto

Pure-Blood symmetric cryptography and NIST elliptic-curve signatures for
`neotales/blood`: AES-128/256 (FIPS 197), AES-CBC with PKCS#7 padding and
AES-CTR (NIST SP 800-38A), PBKDF2-HMAC-SHA256/SHA512 (RFC 8018), Blowfish
and OpenSSH `bcrypt_pbkdf`, SHAKE128/SHAKE256 XOFs (FIPS 202), ECDSA over
NIST P-256 (secp256r1), P-384 (secp384r1), and P-521 (secp521r1) with
RFC 6979 deterministic nonces, RSA (RFC 8017) with PKCS#1 v1.5 and PSS
signatures, and ML-DSA-44/65/87 (FIPS 204). No FFI and no external
dependencies beyond Blood `std` (`std.crypto` HMAC and SHA-2, `std.sys.Random`).
Written for Blood 0.0.19.

> **Pre-alpha, unaudited, and not constant-time.** Blood is pre-alpha
> with no compatibility guarantees before 1.0, and Blood's crypto is
> unaudited. Do not use this package in production or for secrets
> exposed to timing or cache observers. The ECDSA scalar multiplication
> is straightforward schoolbook arithmetic that branches on secret
> bits, so it is not constant-time. CBC and CTR here are
> unauthenticated modes and provide no integrity on their own.

## Install

This package lives at `lib/crypto` in the `neotales/blood` workspace:

```blood
Package { name: "neotales.crypto" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/crypto`.
Call its items with the `neotales.crypto.` prefix, as in the examples below.

## Examples

The snippets assume a `test` block or a function that propagates
failures with `?`. Tests infer their `fails` row, so `?` on a cipher
constructor works directly inside a test. Byte slices are read borrows,
returned `Vec<u8>` values are owned, and `b"..."` literals can fill a
`[u8]` parameter.

### 1. Encrypt one AES-256 block

`Aes256.new` expands the round keys and fails with
`CipherError.InvalidKeyLength` unless the key is exactly 32 bytes
(16 bytes for `Aes128.new`). Block encryption and decryption are
infallible once the cipher exists. `wipe()` takes the cipher as a
`mut` receiver (Blood passes a dot receiver with `mut` automatically)
and zeroes the expanded round keys, so call it when the cipher is done.

```blood
let key = [0u8; 32]
let block = [0u8; 16]
let cipher = neotales.crypto.Aes256.new(key)?
let encrypted = cipher.encrypt_block(block)
assert cipher.decrypt_block(encrypted) == block
cipher.wipe()
```

### 2. Encrypt and decrypt with AES-256-CBC

CBC applies PKCS#7 padding, so the ciphertext length rounds up to the
next multiple of 16 bytes and an exact multiple gains a full padding
block. Decryption checks every byte of the final block against the
padding byte. Failures are `InvalidKeyLength`, `InvalidIvLength` (the
IV must be 16 bytes), `InvalidBlockLength` (empty or ragged
ciphertext), and `InvalidPadding`.

```blood
let key = [0u8; 32]
let iv = [0u8; 16]
let plaintext = b"hello blood"
let ciphertext = neotales.crypto.aes256_cbc_encrypt(key, iv, plaintext)?
assert ciphertext.len() == 16u64
let recovered = neotales.crypto.aes256_cbc_decrypt(key, iv, ciphertext)?
assert std.crypto.ct_eq(recovered, plaintext)
```

### 3. Apply AES-128-CTR

CTR uses the 16-byte IV as a big-endian 128-bit counter that wraps
modulo 2^128 (RFC 3686 / OpenSSH `aes*-ctr`). Applying it encrypts and
decrypts, preserves the input length, and accepts empty input. It
fails only on a bad key or IV length.

```blood
let key = [0u8; 16]
let nonce = [0u8; 16]
let sealed = neotales.crypto.aes128_ctr_apply(key, nonce, b"hello blood")?
assert sealed.len() == 11u64
assert std.crypto.ct_eq(neotales.crypto.aes128_ctr_apply(key, nonce, sealed)?, b"hello blood")
```

### 4. Derive a key with PBKDF2

`iterations` is a `u32` and `dk_len` a `u64`. Zero iterations fail with
`InvalidIterations` and a zero output length with
`InvalidOutputLength`. The iteration count below is illustrative only.
Choose your own work factor and use a fresh random salt per password.

```blood
let derived = neotales.crypto.pbkdf2_hmac_sha256(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived.len() == 32u64
let derived512 = neotales.crypto.pbkdf2_hmac_sha512(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived512.len() == 32u64
```

### 5. Generate a P-256 key and sign

`generate()` needs `{ std.sys.Random }` and fails with
`EcdsaError.RandomError` if the random source cannot supply a key. In
a test, provide the deterministic `std.sys.Random.Fixed` double as
shown. In an application, declare `needs { std.sys.Random }` on the
calling function and provide the real layer at the root. Signing
hashes the message with SHA-256 and derives the nonce with RFC 6979,
so the same key and message always produce the same signature.
`sign` and `verify` are infallible, and `verify` returns `false` for a
bad signature rather than failing.

```blood
provide { std.sys.Random.Fixed } {
    let secret = neotales.crypto.P256SecretKey.generate()?
    let public = secret.public_key()
    let signature = secret.sign(b"hello blood")
    assert public.verify(b"hello blood", signature)
    assert !public.verify(b"tampered", signature)
}
```

### 6. Generate a P-384 key and round-trip SEC1

P-384 mirrors P-256 with 48-byte scalars and digests, SHA-384 hashing,
97-byte uncompressed and 49-byte compressed SEC1 public keys, and
96-byte raw signatures. `from_sec1_bytes` validates the point is on
the curve. `wipe()` zeroes a secret key scalar.

```blood
provide { std.sys.Random.Fixed } {
    let secret = neotales.crypto.P384SecretKey.generate()?
    let public = secret.public_key()
    let signature = secret.sign(b"hello blood")
    assert public.verify(b"hello blood", signature)
    let restored = neotales.crypto.P384PublicKey.from_sec1_bytes(public.to_sec1_compressed())?
    assert restored == public
    let raw = signature.to_bytes()
    assert neotales.crypto.P384Signature.from_bytes(raw)? == signature
    secret.wipe()
}
```

### 7. Generate a P-521 key and sign

P-521 mirrors P-256/P-384 with 66-byte scalars, SHA-512 hashing (a 64-byte
prehash for `sign_prehash`/`verify_prehash`), 133-byte uncompressed and
67-byte compressed SEC1 public keys, and 132-byte raw signatures. Field
multiplication uses the Mersenne form of p = 2^521 - 1.

```blood
provide { std.sys.Random.Fixed } {
    let secret = neotales.crypto.P521SecretKey.generate()?
    let public = secret.public_key()
    let signature = secret.sign(b"hello blood")
    assert public.verify(b"hello blood", signature)
    let restored = neotales.crypto.P521PublicKey.from_sec1_bytes(public.to_sec1_compressed())?
    assert restored == public
    secret.wipe()
}
```

### 8. Squeeze SHAKE output

`Shake128` (168-byte rate) and `Shake256` (136-byte rate) are streaming
XOFs: absorb with `update`, then `finalize` once and draw any number of
bytes with `squeeze`/`squeeze_vec`. The one-shot helpers do all of it.

```blood
let h = neotales.crypto.Shake128.new()
h.update(b"abc")
h.finalize()
let first: [u8; 10] = [0u8; 10]
h.squeeze(mut first)
assert h.squeeze_vec(22u64).len() == 22u64
assert neotales.crypto.shake256(b"abc", 32u64).len() == 32u64
assert std.crypto.ct_eq(neotales.crypto.shake128(b"", 32u64), neotales.crypto.shake128(b"", 32u64))
```

### 9. Derive a key with OpenSSH bcrypt_pbkdf

This is the OpenSSH/OpenBSD key-derivation function (not the `$2a$`
password-hash format). Empty password/salt fail with
`InvalidPasswordLength`/`InvalidSaltLength`, zero rounds with
`InvalidIterations`, and a zero output length with `InvalidOutputLength`.

```blood
let derived = neotales.crypto.bcrypt_pbkdf(b"password", b"salt", 4u32, 32u64)?
assert derived.len() == 32u64
```

### 10. Generate an RSA key and sign

`RsaPrivateKey.generate(bits)` needs `{ std.sys.Random }`, supports 2048,
3072, and 4096 bits with `e = 65537`, and fails with `RsaError` otherwise.
Signing is via CRT; `from_crt_components` imports an existing PKCS#1 key
and validates every CRT relation. PKCS#1 v1.5 signing is deterministic;
PSS uses a fresh 32-byte salt and MGF1-SHA-256.

```blood
provide { std.sys.Random.Fixed } {
    let secret = neotales.crypto.RsaPrivateKey.generate(2048u64)?
    let public = secret.public_key()
    let signature = secret.sign_pkcs1v15_sha256(b"hello blood")?
    assert public.verify_pkcs1v15_sha256(b"hello blood", signature)
    assert !public.verify_pkcs1v15_sha256(b"tampered", signature)
    let pss = secret.sign_pss_sha256(b"hello blood")?
    assert public.verify_pss_sha256(b"hello blood", pss)
}
```

### 11. Derive an ML-DSA key from a seed and sign

`MlDsaSigningKey.from_seed` is the deterministic FIPS 204
`KeyGen_internal`; `sign` uses the empty context and `rnd = 0^32`, so the
same seed and message always produce the same signature. Contexts up to
255 bytes are accepted by `sign_with_context` / `verify_with_context`.
`generate` draws a fresh random seed instead.

```blood
let seed: [u8; 32] = [0u8; 32]
let secret = neotales.crypto.MlDsaSigningKey.from_seed(neotales.crypto.MlDsaLevel.MlDsa44, seed)
let public = secret.verifying_key()
let signature = secret.sign(b"hello blood")
assert public.verify(b"hello blood", signature)
let ctx_sig = secret.sign_with_context(b"hello blood", b"ctx")?
assert public.verify_with_context(b"hello blood", b"ctx", ctx_sig)
assert !public.verify(b"hello blood", ctx_sig)
```

## API overview

- **Block ciphers** — `Aes128.new(key)` (16-byte key) and
  `Aes256.new(key)` (32-byte key), each `fails { CipherError }`, plus
  `encrypt_block(block)` and `decrypt_block(block)` taking and
  returning `[u8; 16]`, and `wipe()`.
- **Modes and KDF** (all `fails { CipherError }`, all returning an
  owned `Vec<u8>`) — `aes128_cbc_encrypt` / `aes128_cbc_decrypt` /
  `aes256_cbc_encrypt` / `aes256_cbc_decrypt(key, iv, data)`,
  `aes128_ctr_apply` / `aes256_ctr_apply(key, iv, data)`, and
  `pbkdf2_hmac_sha256(password, salt, iterations, dk_len)` /
  `pbkdf2_hmac_sha512(...)`.
- **`CipherError`** — `InvalidKeyLength`, `InvalidIvLength`,
  `InvalidBlockLength`, `InvalidPadding`, `InvalidIterations`,
  `InvalidOutputLength`, `InvalidPasswordLength`, `InvalidSaltLength`.
- **Blowfish and bcrypt KDF** — `Blowfish.new(key)` (4..=56 bytes, fails
  with `CipherError`), `encrypt_block`/`decrypt_block` over `[u8; 8]`,
  `wipe()`, and `bcrypt_pbkdf(password, salt, rounds, out_len)` returning
  an owned `Vec<u8>` (all fail with `CipherError`).
- **SHAKE XOFs** — streaming `Shake128.new()` / `Shake256.new()` with
  `update(data)`, `finalize()`, `squeeze(mut out)`, and
  `squeeze_vec(len)`, plus one-shot `shake128(data, out_len)` and
  `shake256(data, out_len)` returning an owned `Vec<u8>`.
- **ECDSA keys and signatures**

  | Type | Operations |
  | --- | --- |
  | `P256SecretKey` / `P384SecretKey` / `P521SecretKey` | `from_bytes` (32/48/66 bytes, scalar in 1..n), `to_bytes`, `generate` (needs `std.sys.Random`), `public_key`, `sign`, `sign_prehash`, `wipe` |
  | `P256PublicKey` / `P384PublicKey` / `P521PublicKey` | `from_sec1_bytes` (65/97/133-byte uncompressed or 33/49/67-byte compressed, validates the point), `to_sec1_uncompressed`, `to_sec1_compressed`, `verify`, `verify_prehash` |
  | `P256Signature` / `P384Signature` / `P521Signature` | public raw `r`/`s` fields, `from_bytes` (64/96/132 bytes, each half in 1..n), `to_bytes` |
  | `EcdsaError` | `InvalidSecretKey`, `InvalidPublicKey`, `InvalidSignature`, `PointNotOnCurve`, `RandomError` |

  Constructors `from_bytes` / `from_sec1_bytes` fail with
  `EcdsaError`, and `generate` fails with `EcdsaError.RandomError`.
  `sign` hashes with SHA-256 (P-256), SHA-384 (P-384), or SHA-512 (P-521)
  while `sign_prehash` takes a 32/48/64-byte digest directly, and the matching
  `verify` / `verify_prehash` return `bool`. Signatures are not
  low-s normalised, matching the RFC 6979 test vectors. The key and
  signature types are `Copy` values, so ordinary calls borrow or copy
  them and only `wipe` mutates the receiver.
- **Low-level field types** — `Fe256`/`Sc256`, `Fe384`/`Sc384`, and
  `Fe521`/`Sc521` (add, sub, mul, sqr, inv, sqrt, byte conversions), the
  associated curve constants, and `Rfc6979_256`/`Rfc6979_384`/`Rfc6979_521`
  are also public for advanced use.
- **RSA** — `BigUint` arbitrary-precision arithmetic (`from_bytes_be`,
  `to_bytes_be` / `to_bytes_be_padded`, `add`, `sub`, `mul`, `div_rem`,
  `mod_pow`, `mod_inv`, `gcd`). `RsaPublicKey.from_components(n, e)`
  (modulus odd, at least 1024 bits; exponent odd, at least 3) with
  `n_bytes`, `e_bytes`, `bit_len`, `byte_len`, `verify_pkcs1v15_sha256` /
  `_sha384` / `_sha512`, and `verify_pss_sha256` (all returning `bool`).
  `RsaPrivateKey.generate(bits)` (2048/3072/4096, `needs { std.sys.Random }`),
  `from_crt_components(n, e, d, p, q, dp, dq, qinv)` validating all CRT
  relations, component accessors (`n_bytes` … `qinv_bytes`), `public_key`,
  `sign_pkcs1v15_sha256` / `_sha384` / `_sha512`, `sign_pss_sha256`, and
  `wipe`. Failures are `RsaError` (`InvalidKeySize`, `InvalidKey`,
  `InvalidSignature`, `MessageTooLong`, `RandomError`).
- **ML-DSA** — `MlDsaLevel` (`MlDsa44`, `MlDsa65`, `MlDsa87`).
  `MlDsaSigningKey.from_seed(level, seed)` (deterministic), `generate(level)`
  (`needs { std.sys.Random }`), `from_bytes(level, bytes)` for the expanded
  key, `level`, `seed` (`Option<[u8; 32]>`), `to_bytes`, `verifying_key`,
  `sign` (empty context, deterministic), `sign_with_context` (fails with
  `MlDsaError.InvalidContext` past 255 bytes), and `wipe`.
  `MlDsaVerifyingKey.from_bytes(level, bytes)`, `level`, `to_bytes`,
  `verify`, and `verify_with_context`. Failures are `MlDsaError`
  (`InvalidSeed`, `InvalidKey`, `InvalidSignature`, `InvalidContext`,
  `RandomError`).

## Layout

- `src/aes.blood`, `src/cbc.blood`, `src/ctr.blood`, `src/pbkdf2.blood`
  — AES block cipher, CBC and CTR modes, and PBKDF2.
- `src/ecdsa.blood` — the shared `EcdsaError` type.
- `src/fe256.blood`, `src/fe384.blood`, `src/fe521.blood` — field and
  scalar arithmetic (P-521 field products use Mersenne folding).
- `src/rfc6979.blood` — RFC 6979 deterministic nonce generation.
- `src/p256.blood`, `src/p384.blood`, `src/p521.blood` — Jacobian point
  arithmetic and the key and signature APIs above.
- `src/shake.blood` — SHAKE128/SHAKE256 Keccak-f[1600] sponge.
- `src/blowfish.blood`, `src/bcrypt_pbkdf.blood` — Blowfish/EksBlowfish
  and OpenSSH `bcrypt_pbkdf`.
- `src/bigint.blood`, `src/rsa.blood` — arbitrary-precision arithmetic and
  RSA keys/signatures (RFC 8017).
- `src/mldsa.blood` — ML-DSA-44/65/87 (FIPS 204).
- `src/cipher_tests.blood`, `src/ecdsa_tests.blood`,
  `src/crypto_parity_tests.blood` — tests using FIPS 197 Appendix C,
  NIST SP 800-38A, RFC 7914, RFC 6979 Appendix A.2.5/A.2.6/A.2.7, FIPS 202,
  and OpenSSH `bcrypt_pbkdf` vectors, plus SEC1, rejection, and
  keygen/sign/verify round-trip tests.
- `src/rsa_mldsa_tests.blood` — BigUint, RSA PKCS#1 v1.5/PSS (OpenSSL 4.1.1
  vectors), RSA-2048 keygen, and ML-DSA deterministic from-seed vectors
  cross-verified with OpenSSL 4.1.1, plus context and rejection tests.

## Test

```sh
blood test lib/crypto
blood check lib/crypto
blood lint lib/crypto
```

## License

MIT (see repository `LICENSE.md`).
