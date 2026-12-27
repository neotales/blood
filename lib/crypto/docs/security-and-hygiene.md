# Security and hygiene

Blood and this package are pre-alpha and unaudited. Do not use them in production, and do not use them for secrets exposed to timing or cache observers. This page states the hygiene rules the API supports, so that callers do not assume guarantees the code does not make.

## Wiping secret material

Key types carry secret material in fields that can be zeroed in place:

| Type | Wipe API | Check |
| --- | --- | --- |
| `Aes128`, `Aes256`, `Blowfish` | `wipe(mut k)`, for example `cipher.wipe()` | `is_wiped(k)` |
| `P256SecretKey`, `P384SecretKey`, `P521SecretKey` | `wipe(mut k)` | `is_wiped(k)` |
| `RsaPrivateKey` | `wipe(mut k)` | `is_wiped(k)` |
| `MlDsaSigningKey` | `wipe(mut k)` | `is_wiped(k)` |
| `MlKemKeypair`, `MlKemDecapsulationKey`, `MlKemSharedSecret` | `wipe(mut k)` | `is_wiped(k)` |
| `HpkeSenderContext`, `HpkeReceiverContext` | `wipe(mut ctx)` | `is_wiped(ctx)` |
| `ShamirShare` | `wipe(mut s)` (zeroes `data`) | `is_wiped(s)` (true when `data` is empty or all zero) |
| `OtpAuthUri` | `wipe(mut u)` (zeroes `secret`) | `is_wiped(u)` |
| `Shake128`, `Shake256` | `wipe(mut h)` | `is_wiped(h)` |
| `BigUint`, `Fe256` / `Sc256`, `Fe384` / `Sc384`, `Fe521` / `Sc521`, `Rfc6979_256` / `Rfc6979_384` / `Rfc6979_521` | `wipe(mut x)` | `is_wiped(x)` |

Most of these types also implement `std.crypto.Wipe`, which gives generic wipe, blank, and transfer operations. The exported `wipe` methods zero the underlying buffers with volatile stores (`std.mem.volatile_zero_slice`).

Rules for callers:

1. Call `wipe()` when you finish with a key, a shared secret, an HPKE context, a Shamir share, or an `OtpAuthUri`. Call it on every exit path, including error paths. In Blood, `defer` runs on all exits, so `defer k.wipe()` is the safest shape when the language allows it for your binding.
2. A wipe replaces the key material in place. The wiped value must not be used for signing, verification of secrets, encapsulation, or decapsulation. `diffie_hellman` rejects a wiped secret key. HPKE contexts report `is_wiped` after wiping.
3. Wiping one copy does not wipe other copies. `clone()` copies secret bytes, so every clone needs its own wipe. Derived byte vectors (for example a PBKDF2 output or a `Vec<u8>` secret) are plain data: wipe is your responsibility there.
4. `is_wiped` reports whether the stored bytes are empty or all zero. Use it in tests and cleanup checks, not as a security decision.

```blood
let key = [7u8; 32]
let cipher = neotales.crypto.Aes256.new(key)?
let encrypted = cipher.encrypt_block([0u8; 16])
assert !cipher.is_wiped()
cipher.wipe()
assert cipher.is_wiped()
```

## Constant-time boundaries

Constant-time is a property of specific operations, not of the whole package. The verified boundaries are:

| Constant-time (stated in source) | Where |
| --- | --- |
| Shamir GF(256) multiplication and inversion: no lookup tables, no secret-dependent branches | `shamir.blood` |
| AES-KW and AES-KWP unwrap: IV and AIV verification in constant time, no key material returned on integrity failure | `aes_kw.blood` |
| ML-KEM shared-secret comparison: `MlKemSharedSecret.ct_eq` uses an accumulator that never branches on its value | `mlkem.blood` |
| HOTP and TOTP verification comparisons go through `neotales.crypto` OTP code delegated to constant-time comparison in the crypto layer | `otp.blood` |

Comparisons of secrets elsewhere should use `std.crypto.ct_eq`. The envelope packages (`neotales.crypto.aesgcm`, `neotales.crypto.aescbc`) verify tags and HMACs with constant-time comparison before releasing plaintext.

Not guaranteed constant-time:

- AES block encryption and decryption, CBC, and CTR timing and cache behaviour.
- `BigUint` arithmetic and RSA operations.
- ECDSA and ECDH scalar multiplication timing beyond the deterministic nonce generation. RFC 6979 removes the random nonce dependency, but it does not make the whole signing operation constant-time.
- ML-DSA signing and verification timing.
- Any `Vec<u8>` equality check you write yourself with `==`, which can short-circuit.

Treat this package as unsuitable for environments where a timing or cache side channel is in scope.

## Randomness layers: `std.sys.Random`

Functions that need fresh randomness declare `needs { std.sys.Random }`. The layer you provide decides the bytes:

| Layer | Use | Warning |
| --- | --- | --- |
| `std.sys.Random.Live` | Production entropy from the operating system | Use this in applications. It is the only layer that gives fresh bytes per call. |
| `std.sys.Random.Fixed` | Deterministic tests | It repeats the same bytes on every call. Keys, salts, IVs, nonces, and Shamir coefficients generated under `Fixed` are predictable and must never protect real data. |

Callers must provide the layer explicitly:

```blood
provide { std.sys.Random.Live } {
    let secret = neotales.crypto.P256SecretKey.generate()?
    let signature = secret.sign(b"hello blood")
    assert secret.public_key().verify(b"hello blood", signature)
}
```

Functions with a `needs { std.sys.Random }` signature include key generation (`P256SecretKey.generate`, `MlKemKeypair.generate`, `MlDsaSigningKey.generate`, `RsaPrivateKey.generate`), encapsulation (`MlKemEncapsulationKey.encapsulate`, `xwing_encapsulate`, `xwing_generate_keypair`), HPKE sender setup (`hpke_seal_base`, `hpke_setup_base_s`), RSA-PSS signing (`sign_pss_sha256`), and `shamir_split`. The deterministic variants (`encapsulate_deterministic`, `hpke_seal_base_deterministic`, `shamir_split_with_coeffs`, `MlDsaSigningKey.from_seed`, `MlKemKeypair.from_seed`) take caller-supplied seed material instead and exist for test vectors and interop fixtures. Caller-supplied deterministic material must come from a secret source you control; never reuse it across messages.

scrypt and PBKDF2 are deterministic given password, salt, and parameters. Salt generation is the caller's job, and weak or reused salts weaken both.

## CBC and CTR provide no integrity

`aes128_cbc_encrypt` / `aes256_cbc_encrypt` and `aes128_ctr_apply` / `aes256_ctr_apply` are unauthenticated primitives:

- CBC decryption errors (bad length, bad padding) leak information. Never expose distinct CBC decryption errors to an attacker, or you build a padding oracle. If you need authenticated ciphertext, use `neotales.crypto.aescbc` (encrypt-then-MAC, MAC verified before decryption) or `neotales.crypto.aesgcm`.
- CTR is a stream mode. Reusing a `(key, nonce)` pair leaks the XOR of the two plaintexts. Generate a fresh nonce per message under `std.sys.Random.Live` and never reuse it.
- Neither mode authenticates the IV or nonce. Tampering is undetected at this layer.

For authenticated encryption of payloads, prefer the envelope packages:

- `neotales.crypto.aesgcm` for new single-shot payloads (PBKDF2 plus AES-GCM).
- `neotales.crypto.aescbc` for the CBC plus HMAC format compatible with dn-crypto and js-crypto.

For hybrid public-key encryption, use HPKE base mode (`hpke_seal_base`) or the `neotales.age` package. For key wrapping, use AES-KW or AES-KWP.

## Error handling

Errors are typed enums (`CipherError`, `EcdsaError`, `AesKwError`, `MlKemError`, `XWingError`, `HpkeError`, `MlDsaError`, `RsaError`, `ScryptError`, `ShamirError`, `OtpError`). Handle them by variant. Do not print secret inputs in error messages, and do not echo keys, passwords, or plaintext into logs. Unwrap failures return no key material, so a failed `aes128_kw_unwrap` gives the caller nothing to misuse.
