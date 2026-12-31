# neotales.crypto

Pure Blood AES (including AES-KW and AES-KWP key wrapping), PBKDF2, scrypt, bcrypt_pbkdf, SHAKE, ECDSA and ECDH on P-256, P-384, and P-521, RSA, ML-DSA, ML-KEM-512, ML-KEM-768, and ML-KEM-1024, X-Wing, HPKE, Shamir, and HOTP/TOTP primitives built only on Blood `std`, plus PHC password hashing (Argon2id, scrypt, PBKDF2, bcrypt) and unbiased secret generation.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/crypto --name neotales.crypto
```

Blood and this package are pre-alpha and unaudited. Do not use this package in production or for secrets exposed to timing or cache observers. The Shamir GF(256) arithmetic is constant-time. The other primitives are not guaranteed constant-time, and CBC and CTR modes provide no integrity on their own.

## What you can do

**Encrypt one AES-256 block.** 🔐 Call `wipe()` when you finish with the cipher.

```blood
let key = [0u8; 32]
let block = [0u8; 16]
let cipher = neotales.crypto.Aes256.new(key)?
let encrypted = cipher.encrypt_block(block)
assert cipher.decrypt_block(encrypted) == block
cipher.wipe()
```

**Encrypt with AES-256-CBC and AES-128-CTR.** 🔄 Compare recovered plaintext with `std.crypto.ct_eq`.

```blood
let key256 = [0u8; 32]
let iv = [0u8; 16]
let plaintext = b"hello blood"
let ciphertext = neotales.crypto.aes256_cbc_encrypt(key256, iv, plaintext)?
assert ciphertext.len() == 16u64
let recovered = neotales.crypto.aes256_cbc_decrypt(key256, iv, ciphertext)?
assert std.crypto.ct_eq(recovered, plaintext)

let key128 = [0u8; 16]
let nonce = [0u8; 16]
let sealed = neotales.crypto.aes128_ctr_apply(key128, nonce, b"hello blood")?
assert sealed.len() == 11u64
assert std.crypto.ct_eq(neotales.crypto.aes128_ctr_apply(key128, nonce, sealed)?, b"hello blood")
```

**Derive a key with PBKDF2.** 🗝️ Both HMAC-SHA256 and HMAC-SHA512 variants return the requested length.

```blood
let derived = neotales.crypto.pbkdf2_hmac_sha256(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived.len() == 32u64
let derived512 = neotales.crypto.pbkdf2_hmac_sha512(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived512.len() == 32u64
```

**Generate a P-256 key and sign.** ✍️ `generate()` draws randomness from the provided `std.sys.Random` layer.

```blood
provide { std.sys.Random.Fixed } {
    let secret = neotales.crypto.P256SecretKey.generate()?
    let public = secret.public_key()
    let signature = secret.sign(b"hello blood")
    assert public.verify(b"hello blood", signature)
    assert !public.verify(b"tampered", signature)
}
```

**Wrap key material with AES-KW or AES-KWP.** 🔐 RFC 3394 AES-KW wraps a multiple of 8 bytes with at least two blocks, and RFC 5649 AES-KWP wraps any non-empty plaintext length. Unwrap verifies the IV or AIV in constant time and returns no key material on an integrity failure.

```blood
let kek = [0u8; 16]
let wrapped = neotales.crypto.aes128_kw_wrap(kek, [1u8; 16])?
assert std.crypto.ct_eq(neotales.crypto.aes128_kw_unwrap(kek, wrapped)?, [1u8; 16])
let wrapped_padded = neotales.crypto.aes128_kwp_wrap(kek, b"hello blood")?
assert std.crypto.ct_eq(neotales.crypto.aes128_kwp_unwrap(kek, wrapped_padded)?, b"hello blood")
```

**Establish a shared secret with ECDH.** 🔐 `P256SecretKey`, `P384SecretKey`, and `P521SecretKey` each expose `diffie_hellman(peer)`, which rejects an off-curve peer and a wiped secret key. Both parties derive the same shared secret.

```blood
provide { std.sys.Random.Fixed } {
    let alice = neotales.crypto.P256SecretKey.generate()?
    let bob = neotales.crypto.P256SecretKey.generate()?
    let shared = alice.diffie_hellman(bob.public_key())?
    assert std.crypto.ct_eq(shared, bob.diffie_hellman(alice.public_key())?)
}
```

**Establish a shared secret with ML-KEM.** 🔐 FIPS 203 ML-KEM-512, ML-KEM-768, and ML-KEM-1024 use `MlKemKeypair`, `MlKemEncapsulationKey`, `MlKemDecapsulationKey`, and `MlKemSharedSecret`. Pick the parameter set with `.MlKem512`, `.MlKem768`, or `.MlKem1024`.

```blood
provide { std.sys.Random.Live } {
    let keypair = neotales.crypto.MlKemKeypair.generate(.MlKem768)?
    let (ciphertext, shared) = keypair.encapsulation_key().encapsulate()?
    let recovered = keypair.decapsulation_key().decapsulate(ciphertext.to_bytes())?
    assert neotales.crypto.MlKemSharedSecret.ct_eq(shared, recovered)
}
```

**Combine ML-KEM-768 with X25519 in X-Wing.** 🪽 The X-Wing hybrid KEM pairs ML-KEM-768 with X25519, so the shared secret depends on both. `xwing_generate_keypair()` returns a 32-byte seed and the combined public key.

```blood
provide { std.sys.Random.Live } {
    let (seed, public_key) = neotales.crypto.xwing_generate_keypair()?
    let (ciphertext, shared) = neotales.crypto.xwing_encapsulate(public_key)?
    assert std.crypto.ct_eq(neotales.crypto.xwing_decapsulate(seed, ciphertext)?, shared)
}
```

**Seal a message with HPKE base mode.** 📦 RFC 9180 HPKE base mode supports the `DHKEM(X25519, HKDF-SHA256)` and X-Wing KEMs with HKDF-SHA256 and AES-256-GCM, ChaCha20-Poly1305, or ExportOnly. The one-shot helpers below seal and open; `hpke_setup_base_s` and `hpke_setup_base_r` give you sender and receiver contexts with `seal`, `open`, and `export` for streaming sequences.

```blood
provide { std.sys.Random.Live } {
    let (secret_key, public_key) = neotales.crypto.hpke_derive_keypair(.DhkemX25519HkdfSha256, [7u8; 32])?
    let (encapsulated, ciphertext) = neotales.crypto.hpke_seal_base(.DhkemX25519HkdfSha256, .HkdfSha256, .Aes256Gcm, public_key, b"info", b"aad", b"hello hpke")?
    let recovered = neotales.crypto.hpke_open_base(.DhkemX25519HkdfSha256, .HkdfSha256, .Aes256Gcm, encapsulated, secret_key, b"info", b"aad", ciphertext)?
    assert std.crypto.ct_eq(recovered, b"hello hpke")
}
```

**Derive a key with scrypt.** 🔑 RFC 7914 `scrypt` takes validated parameters from `ScryptParams.new(log_n, r, p)` and returns the requested output length.

```blood
let params = neotales.crypto.ScryptParams.new(14u8, 8u32, 1u32)?
let derived = neotales.crypto.scrypt(b"correct horse", b"random salt", params, 32u64)?
assert derived.len() == 32u64
```

**Generate a secret with a builder.** 🎲 `SecretGenerator` draws every character with unbiased rejection sampling (`random_uniform_u64`); `defaults()` adds upper/lower/digits/special-safe with the default complexity validator, and `generate_validated` redraws rejected candidates (capped, then `PolicyUnsatisfiable`) instead of looping forever.

```blood
provide { std.sys.Random.Live } {
    let pw = neotales.crypto.SecretGenerator.defaults().generate(20u64)?
    assert pw.len() == 20u64
    let token = neotales.crypto.SecretGenerator.new()
        .add(neotales.crypto.CHARSET_LOWER)
        .add(neotales.crypto.CHARSET_DIGITS)
        .exclude_ambiguous()
        .generate(24u64)?
    assert token.len() == 24u64
    let policy_pw = neotales.crypto.PasswordPolicy.default().with_length(16u64).with_exclude_ambiguous(true).generate()?
    assert policy_pw.len() == 16u64
}
```

**Hash a password in PHC format.** 🔐 `PasswordHasher.default()` is Argon2id with OWASP parameters; presets cover scrypt, PBKDF2-HMAC-SHA256/384/512, and bcrypt (`$2b$` generation, `$2a$`/`$2b$`/`$2y$` verification). Verification follows the stored parameters but rejects them with `ParameterLimitExceeded` when they exceed the hasher's DoS-safe caps, before deriving anything.

```blood
provide { std.sys.Random.Live } {
    let hasher = neotales.crypto.PasswordHasher.default()
    let encoded = hasher.hash_str("correct horse")?
    assert hasher.verify_str("correct horse", encoded)?
    assert !hasher.verify_str("wrong horse", encoded)?
    assert !hasher.needs_rehash(encoded)
    let bcrypt = neotales.crypto.PasswordHasher.bcrypt().with_bcrypt_cost(12u32)
    let bcrypt_encoded = bcrypt.hash_str("correct horse")?
    assert bcrypt_encoded.len() == 60u64
    assert bcrypt.verify_str("correct horse", bcrypt_encoded)?
}
```

**Split a secret with Shamir's secret sharing.** 🧩 `shamir_split` splits a secret into `total` shares and any `threshold` of them recombine with `shamir_combine`. The GF(256) arithmetic is constant-time.

```blood
provide { std.sys.Random.Live } {
    let secret: Vec<u8> = std.bytes.of_str("correct horse")
    let shares = neotales.crypto.shamir_split(secret.clone(), 3u8, 5u8)?
    let subset = [shares[4].clone(), shares[1].clone(), shares[3].clone()]
    assert std.crypto.ct_eq(neotales.crypto.shamir_combine(subset)?, secret)
}
```

**Generate and verify one-time codes.** ⏱️ RFC 4226 HOTP and RFC 6238 TOTP use SHA-1, SHA-256, or SHA-512. `OtpAuthUri.parse` and `OtpAuthUri.format` read and write `otpauth://` URIs, including the Base32 secret.

```blood
let secret: Vec<u8> = std.bytes.of_str("12345678901234567890")
assert neotales.crypto.hotp(secret.clone(), 0u64, 6u32, .Sha1)? == "755224"
let code = neotales.crypto.totp_at(secret.clone(), 59u64, 30u64, 8u32, .Sha1)?
assert code.code == "94287082"
assert neotales.crypto.verify_totp_at(secret.clone(), code.code, 59u64, 30u64, 8u32, .Sha1, 1u64)?

let parsed = neotales.crypto.OtpAuthUri.parse("otpauth://totp/label?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ")?
assert neotales.crypto.OtpAuthUri.parse(neotales.crypto.OtpAuthUri.format(parsed)?)? == parsed
```

**Seal a payload envelope with a companion package.** 📦 Wire-format envelopes live in [`neotales.crypto.aesgcm`](aesgcm/README.md) for single-shot PBKDF2 plus AES-GCM and [`neotales.crypto.aescbc`](aescbc/README.md) for single-shot PBKDF2 plus AES-CBC with encrypt-then-MAC. Both build on the primitives in this package.

**Read the deep-dive docs.** 📚 [Algorithms](docs/algorithms.md) is the full primitive matrix with a supported vs not yet supported table. [Security and hygiene](docs/security-and-hygiene.md) states the wipe rules and the constant-time boundaries. [Recipes](docs/recipes.md) collects pasteable snippets for KEMs, HPKE, signing, KDFs, wrapping, Shamir, and OTPs.

## Licence

[MIT](../../LICENSE.md)
