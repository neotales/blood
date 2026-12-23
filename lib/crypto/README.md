# crypto

Pure-Blood symmetric cryptography and NIST elliptic-curve signatures for
`neotales/blood`: AES-128/256 (FIPS 197), AES-CBC with PKCS#7 padding and
AES-CTR (NIST SP 800-38A), PBKDF2-HMAC-SHA256/SHA512 (RFC 8018), and
ECDSA over NIST P-256 (secp256r1) and P-384 (secp384r1) with RFC 6979
deterministic nonces. No FFI and no external dependencies beyond Blood
`std` (`std.crypto` HMAC, `std.sys.Random`).

> **Pre-alpha, unaudited, and not constant-time.** Blood is pre-1.0 with
> no backward compatibility guarantees, and its crypto is unaudited. The
> ECDSA arithmetic is straightforward (32-bit-limb schoolbook
> multiplication with bitwise modular reduction, Fermat inversion,
> Jacobian points) and is **not** constant-time — scalar multiplication
> branches on secret bits. Do not use this package in production or for
> secrets exposed to timing/cache observers.

## Symmetric API

- `Aes128` / `Aes256` — block ciphers: `new(key)`, `encrypt_block`,
  `decrypt_block`, `wipe` (zeroes expanded round keys).
- `aes128_cbc_encrypt` / `aes128_cbc_decrypt` / `aes256_cbc_encrypt` /
  `aes256_cbc_decrypt` — CBC with PKCS#7 padding; decrypt validates
  padding over all 16 final-block bytes.
- `aes128_ctr_apply` / `aes256_ctr_apply` — CTR with a big-endian
  128-bit counter (RFC 3686 / OpenSSH `aes*-ctr`); apply encrypts and
  decrypts. The counter wraps modulo 2^128.
- `pbkdf2_hmac_sha256` / `pbkdf2_hmac_sha512` — PBKDF2 key derivation.

All symmetric failures return `CipherError` (`InvalidKeyLength`,
`InvalidIvLength`, `InvalidBlockLength`, `InvalidPadding`,
`InvalidIterations`, `InvalidOutputLength`).

## ECDSA API

| Type | Operations |
| --- | --- |
| `P256SecretKey` / `P384SecretKey` | `from_bytes`, `to_bytes`, `generate` (needs `std.sys.Random`), `public_key`, `sign`, `sign_prehash`, `wipe` |
| `P256PublicKey` / `P384PublicKey` | `from_sec1_bytes` (validates the point is on the curve), `to_sec1_uncompressed`, `to_sec1_compressed`, `verify`, `verify_prehash` |
| `P256Signature` / `P384Signature` | raw `r`/`s` fields, `from_bytes`, `to_bytes` |
| `EcdsaError` | `InvalidSecretKey`, `InvalidPublicKey`, `InvalidSignature`, `PointNotOnCurve`, `RandomError` |

Signing hashes with SHA-256 (P-256) or SHA-384 (P-384) and derives the
nonce with RFC 6979 HMAC-DRBG, so signatures are deterministic.
Signatures are not low-s normalised, matching the RFC 6979 test vectors;
verifiers accept either `s` value, as usual for ECDSA. The underlying
field/scalar types (`Fe256`/`Sc256`, `Fe384`/`Sc384`) and curve constants
(`P256_P`, `P256_B`, `P256_GX`, `P256_GY`, `P256_N`, and their P-384
counterparts) are also public.

## Layout

- `src/aes.blood`, `src/cbc.blood`, `src/ctr.blood`, `src/pbkdf2.blood`
  — AES block cipher, CBC and CTR modes, and PBKDF2.
- `src/ecdsa.blood` — the shared `EcdsaError` type.
- `src/fe256.blood`, `src/fe384.blood` — field and scalar arithmetic
  modulo `p` and `n` (add, sub, mul, sqr, inv, sqrt via `(p+1)/4` since
  `p ≡ 3 (mod 4)`).
- `src/rfc6979.blood` — RFC 6979 deterministic nonce generation.
- `src/p256.blood`, `src/p384.blood` — Jacobian point arithmetic and the
  key/signature APIs above.
- `src/cipher_tests.blood`, `src/ecdsa_tests.blood` — known-answer and
  behaviour tests (see below).

## Tests

Official vectors: FIPS 197 Appendix C.1/C.3, NIST SP 800-38A
F.2.1/F.2.5 (CBC, padding block excluded) and F.5.1/F.5.5 (CTR),
RFC 7914 PBKDF2-HMAC-SHA256, and RFC 6979 Appendix A.2.5/A.2.6, plus
SEC1, rejection, and keygen/sign/verify round-trip tests.

Run from the repository root:

```sh
blood test
blood check
blood lint
```

## License

MIT (see repository `LICENSE.md`).
