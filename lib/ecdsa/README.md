# ecdsa

Pure-Blood NIST P-256 (secp256r1) and P-384 (secp384r1) ECDSA for Blood
`std`-only consumers such as `lib/x509`: secret-key generation, RFC 6979
deterministic signing, verification, and SEC1 point encoding/decoding
(uncompressed and compressed). No FFI and no external dependencies.

> **Pre-alpha and unaudited.** Blood and its crypto are pre-alpha. This
> arithmetic is straightforward (32-bit-limb schoolbook multiplication with
> bitwise modular reduction, Fermat inversion, Jacobian points) and is
> **not** constant-time — scalar multiplication branches on secret bits.
> Do not use it in production or for secrets exposed to timing/cache
> observers.

## API

| Type | Operations |
| --- | --- |
| `P256SecretKey` / `P384SecretKey` | `from_bytes`, `to_bytes`, `generate` (needs `std.sys.Random`), `public_key`, `sign`, `sign_prehash`, `wipe` |
| `P256PublicKey` / `P384PublicKey` | `from_sec1_bytes` (validates the point is on the curve), `to_sec1_uncompressed`, `to_sec1_compressed`, `verify`, `verify_prehash` |
| `P256Signature` / `P384Signature` | raw `r`/`s` fields, `from_bytes`, `to_bytes` |
| `EcdsaError` | `InvalidSecretKey`, `InvalidPublicKey`, `InvalidSignature`, `PointNotOnCurve`, `RandomError` |

Signing hashes with SHA-256 (P-256) or SHA-384 (P-384) and derives the nonce
with RFC 6979 HMAC-DRBG, so signatures are deterministic. Signatures are not
low-s normalised, matching the RFC 6979 test vectors; verifiers accept either
`s` value, as usual for ECDSA.

## Layout

- `src/fe256.blood`, `src/fe384.blood` — field and scalar arithmetic modulo
  `p` and `n` (add, sub, mul, sqr, inv, sqrt via `(p+1)/4` since `p ≡ 3 (mod 4)`).
- `src/rfc6979.blood` — RFC 6979 deterministic nonce generation.
- `src/p256.blood`, `src/p384.blood` — Jacobian point arithmetic and the
  key/signature APIs above.
- `src/ecdsa.blood` — the shared `EcdsaError` type.
- `src/ecdsa_tests.blood` — RFC 6979 Appendix A.2.5/A.2.6 known-answer tests
  plus SEC1, rejection, and keygen/sign/verify round-trip tests.

Run from the repository root: `blood test`, `blood check`, `blood lint`.
