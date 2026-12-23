# crypto

Pure-Blood symmetric cryptography and NIST elliptic-curve signatures for
`neotales/blood`: AES-128/256 (FIPS 197), AES-CBC with PKCS#7 padding and
AES-CTR (NIST SP 800-38A), PBKDF2-HMAC-SHA256/SHA512 (RFC 8018), and
ECDSA over NIST P-256 (secp256r1) and P-384 (secp384r1) with RFC 6979
deterministic nonces. No FFI and no external dependencies beyond Blood
`std` (`std.crypto` HMAC and SHA-2, `std.sys.Random`). Written for
Blood 0.0.19.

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
Package { name: "crypto" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/crypto`.
Call its items with the `crypto.` prefix, as in the examples below.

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
let cipher = crypto.Aes256.new(key)?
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
let ciphertext = crypto.aes256_cbc_encrypt(key, iv, plaintext)?
assert ciphertext.len() == 16u64
let recovered = crypto.aes256_cbc_decrypt(key, iv, ciphertext)?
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
let sealed = crypto.aes128_ctr_apply(key, nonce, b"hello blood")?
assert sealed.len() == 11u64
assert std.crypto.ct_eq(crypto.aes128_ctr_apply(key, nonce, sealed)?, b"hello blood")
```

### 4. Derive a key with PBKDF2

`iterations` is a `u32` and `dk_len` a `u64`. Zero iterations fail with
`InvalidIterations` and a zero output length with
`InvalidOutputLength`. The iteration count below is illustrative only.
Choose your own work factor and use a fresh random salt per password.

```blood
let derived = crypto.pbkdf2_hmac_sha256(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived.len() == 32u64
let derived512 = crypto.pbkdf2_hmac_sha512(b"correct horse", b"random salt", 1000u32, 32u64)?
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
    let secret = crypto.P256SecretKey.generate()?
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
    let secret = crypto.P384SecretKey.generate()?
    let public = secret.public_key()
    let signature = secret.sign(b"hello blood")
    assert public.verify(b"hello blood", signature)
    let restored = crypto.P384PublicKey.from_sec1_bytes(public.to_sec1_compressed())?
    assert restored == public
    let raw = signature.to_bytes()
    assert crypto.P384Signature.from_bytes(raw)? == signature
    secret.wipe()
}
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
  `InvalidOutputLength`.
- **ECDSA keys and signatures**

  | Type | Operations |
  | --- | --- |
  | `P256SecretKey` / `P384SecretKey` | `from_bytes` (32/48 bytes, scalar in 1..n), `to_bytes`, `generate` (needs `std.sys.Random`), `public_key`, `sign`, `sign_prehash`, `wipe` |
  | `P256PublicKey` / `P384PublicKey` | `from_sec1_bytes` (65/97-byte uncompressed or 33/49-byte compressed, validates the point), `to_sec1_uncompressed`, `to_sec1_compressed`, `verify`, `verify_prehash` |
  | `P256Signature` / `P384Signature` | public raw `r`/`s` fields, `from_bytes` (64/96 bytes, each half in 1..n), `to_bytes` |
  | `EcdsaError` | `InvalidSecretKey`, `InvalidPublicKey`, `InvalidSignature`, `PointNotOnCurve`, `RandomError` |

  Constructors `from_bytes` / `from_sec1_bytes` fail with
  `EcdsaError`, and `generate` fails with `EcdsaError.RandomError`.
  `sign` hashes with SHA-256 (P-256) or SHA-384 (P-384) while
  `sign_prehash` takes a 32/48-byte digest directly, and the matching
  `verify` / `verify_prehash` return `bool`. Signatures are not
  low-s normalised, matching the RFC 6979 test vectors. The key and
  signature types are `Copy` values, so ordinary calls borrow or copy
  them and only `wipe` mutates the receiver.
- **Low-level field types** — `Fe256`/`Sc256` and `Fe384`/`Sc384` (add,
  sub, mul, sqr, inv, sqrt, byte conversions), the associated curve
  constants, and `Rfc6979_256`/`Rfc6979_384` are also public for
  advanced use.

## Layout

- `src/aes.blood`, `src/cbc.blood`, `src/ctr.blood`, `src/pbkdf2.blood`
  — AES block cipher, CBC and CTR modes, and PBKDF2.
- `src/ecdsa.blood` — the shared `EcdsaError` type.
- `src/fe256.blood`, `src/fe384.blood` — field and scalar arithmetic.
- `src/rfc6979.blood` — RFC 6979 deterministic nonce generation.
- `src/p256.blood`, `src/p384.blood` — Jacobian point arithmetic and
  the key and signature APIs above.
- `src/cipher_tests.blood`, `src/ecdsa_tests.blood` — tests using
  FIPS 197 Appendix C, NIST SP 800-38A, RFC 7914, and RFC 6979
  Appendix A.2.5/A.2.6 vectors, plus SEC1, rejection, and
  keygen/sign/verify round-trip tests.

## Test

```sh
blood test lib/crypto
blood check lib/crypto
blood lint lib/crypto
```

## License

MIT (see repository `LICENSE.md`).
