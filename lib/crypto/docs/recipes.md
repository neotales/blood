# Recipes

Pasteable Blood 0.0.29 snippets for `neotales.crypto`. Each snippet shows the import-free qualified call (the package namespace is `neotales.crypto`) and the `provide` layer where randomness is needed. Blood and this package are pre-alpha and unaudited; do not use them in production.

## AES block, CBC, and CTR

```blood
let key = [0u8; 32]
let block = [0u8; 16]
let cipher = neotales.crypto.Aes256.new(key)?
let encrypted = cipher.encrypt_block(block)
assert cipher.decrypt_block(encrypted) == block
cipher.wipe()
assert cipher.is_wiped()
```

```blood
let key256 = [0u8; 32]
let iv = [0u8; 16]
let plaintext = b"hello blood"
let ciphertext = neotales.crypto.aes256_cbc_encrypt(key256, iv, plaintext)?
assert ciphertext.len() == 16u64
let recovered = neotales.crypto.aes256_cbc_decrypt(key256, iv, ciphertext)?
assert std.crypto.ct_eq(recovered, plaintext)
```

```blood
let key128 = [0u8; 16]
let nonce = [0u8; 16]
let sealed = neotales.crypto.aes128_ctr_apply(key128, nonce, b"hello blood")?
assert sealed.len() == 11u64
assert std.crypto.ct_eq(neotales.crypto.aes128_ctr_apply(key128, nonce, sealed)?, b"hello blood")
```

CBC and CTR provide no integrity. For authenticated payloads use `neotales.crypto.aesgcm` or `neotales.crypto.aescbc`. See [Security and hygiene](security-and-hygiene.md).

## Key wrapping with AES-KW and AES-KWP

```blood
let kek = [0u8; 16]
let wrapped = neotales.crypto.aes128_kw_wrap(kek, [1u8; 16])?
assert std.crypto.ct_eq(neotales.crypto.aes128_kw_unwrap(kek, wrapped)?, [1u8; 16])
let wrapped_padded = neotales.crypto.aes128_kwp_wrap(kek, b"hello blood")?
assert std.crypto.ct_eq(neotales.crypto.aes128_kwp_unwrap(kek, wrapped_padded)?, b"hello blood")
```

AES-192 and AES-256 variants (`aes192_kw_wrap`, `aes256_kw_wrap`, `aes192_kwp_wrap`, `aes256_kwp_wrap`, and the matching unwraps) follow the same shape. Unwrap verifies the IV or AIV in constant time and returns no key material on failure.

## Key derivation: PBKDF2, scrypt, and bcrypt_pbkdf

```blood
let derived = neotales.crypto.pbkdf2_hmac_sha256(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived.len() == 32u64
let derived384 = neotales.crypto.pbkdf2_hmac_sha384(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived384.len() == 32u64
let derived512 = neotales.crypto.pbkdf2_hmac_sha512(b"correct horse", b"random salt", 1000u32, 32u64)?
assert derived512.len() == 32u64
```

```blood
let params = neotales.crypto.ScryptParams.new(14u8, 8u32, 1u32)?
let derived = neotales.crypto.scrypt(b"correct horse", b"random salt", params, 32u64)?
assert derived.len() == 32u64
let capped = neotales.crypto.ScryptParams.new_with_max_memory(14u8, 8u32, 1u32, 268435456u64)?
let derived_capped = neotales.crypto.scrypt_with_max_memory(b"correct horse", b"random salt", capped, 32u64, 268435456u64)?
assert derived_capped.len() == 32u64
```

```blood
let salt: Vec<u8> = std.bytes.of_str("random salt 1234")
let derived = neotales.crypto.bcrypt_pbkdf(b"correct horse", salt.clone(), 16u32, 32u64)?
assert derived.len() == 32u64
```

## Secret and password generation

```blood
provide { std.sys.Random.Live } {
    let pw = neotales.crypto.SecretGenerator.defaults().generate(20u64)?
    assert pw.len() == 20u64
    let gen = neotales.crypto.SecretGenerator.new()
        .add(neotales.crypto.CHARSET_UPPER)
        .add(neotales.crypto.CHARSET_LOWER)
        .add(neotales.crypto.CHARSET_DIGITS)
        .exclude_ambiguous()
    let token = gen.generate_validated(24u64, { s => s.contains("X") })?
    assert token.len() == 24u64 && token.contains("X")
    let raw = neotales.crypto.SecretGenerator.new().add(neotales.crypto.CHARSET_LOWER).generate_bytes(16u64)?
    assert raw.len() == 16u64
}
```

`generate` enforces the default validator when `with_default_validator()` (or `SecretGenerator.defaults()`) was used; call `without_validator()` to disable it. `generate_validated` redraws rejected candidates (volatile-zeroized) up to `SECRET_GENERATOR_MAX_ATTEMPTS` (1024) times, then fails with `PolicyUnsatisfiable`.

```blood
provide { std.sys.Random.Live } {
    let policy = neotales.crypto.PasswordPolicy.default()
        .with_length(16u64)
        .with_exclude_ambiguous(true)
        .with_require_each_class(true)
    let pw = policy.generate()?
    assert pw.len() == 16u64
}
```

## Password hashing

```blood
provide { std.sys.Random.Live } {
    let hasher = neotales.crypto.PasswordHasher.default()
    let encoded = hasher.hash_str("correct horse")?
    assert encoded.starts_with("$$argon2id$$v=19$$m=19456,t=2,p=1$$")
    assert hasher.verify_str("correct horse", encoded)?
    assert !hasher.verify_str("wrong horse", encoded)?
    assert !hasher.needs_rehash(encoded)
    let fast = neotales.crypto.PasswordHasher.fast_for_tests()
    assert hasher.verify_status(b"correct horse", fast.hash_str("correct horse")?)? == .ValidNeedsRehash
}
```

Pick an algorithm preset (`PasswordHasher.scrypt()`, `.pbkdf2_sha256()`, `.pbkdf2_sha384()`, `.pbkdf2_sha512()`, `.bcrypt()`) and tune costs with the `with_*` builders, for example `PasswordHasher.bcrypt().with_bcrypt_cost(12u32)` or `PasswordHasher.scrypt().with_scrypt_params(15u8, 8u32, 1u32)`. Verification follows the parameters stored in the encoded string, rejecting stored parameters above the hasher's caps with `ParameterLimitExceeded` before deriving.

```blood
provide { std.sys.Random.Live } {
    let bcrypt = neotales.crypto.PasswordHasher.bcrypt()
    let encoded = bcrypt.hash_str("hello")?
    assert encoded.len() == 60u64 && encoded.starts_with("$$2b$$12$$")
    assert bcrypt.verify_str("hello", encoded)?
    // Legacy $2a$ hashes verify (Openwall test vector for "") but need a rehash.
    assert bcrypt.verify_str("", "$$2a$$06$$DCq7YPn5Rq63x1Lad4cll.TV4S6ytwfsfvkgY8jIucDrjc8deX1s.")?
    assert bcrypt.needs_rehash("$$2a$$06$$DCq7YPn5Rq63x1Lad4cll.TV4S6ytwfsfvkgY8jIucDrjc8deX1s.")
}
```

bcrypt passwords are limited to 72 bytes (`PasswordTooLong` above that); generation emits `$2b$`, and `$2a$` / `$2b$` / `$2y$` encodings all verify.

## ECDSA signing and ECDH on P-256, P-384, and P-521

```blood
provide { std.sys.Random.Fixed } {
    let secret = neotales.crypto.P256SecretKey.generate()?
    let public = secret.public_key()
    let signature = secret.sign(b"hello blood")
    assert public.verify(b"hello blood", signature)
    assert !public.verify(b"tampered", signature)
    secret.wipe()
}
```

```blood
provide { std.sys.Random.Fixed } {
    let alice = neotales.crypto.P256SecretKey.generate()?
    let bob = neotales.crypto.P256SecretKey.generate()?
    let shared = alice.diffie_hellman(bob.public_key())?
    assert std.crypto.ct_eq(shared, bob.diffie_hellman(alice.public_key())?)
}
```

The same method set exists for `P384SecretKey` / `P384PublicKey` / `P384Signature` and `P521SecretKey` / `P521PublicKey` / `P521Signature`. Prehashed forms are `sign_prehash` and `verify_prehash`. SEC1 encodings go through `from_sec1_bytes`, `to_sec1_compressed`, and `to_sec1_uncompressed`.

## RSA signing

```blood
provide { std.sys.Random.Fixed } {
    let key = neotales.crypto.RsaPrivateKey.generate(2048u64)?
    let public = key.public_key()
    let sig15 = key.sign_pkcs1v15_sha256(b"hello blood")?
    assert public.verify_pkcs1v15_sha256(b"hello blood", sig15)
    assert !public.verify_pkcs1v15_sha256(b"tampered", sig15)
}
```

```blood
provide { std.sys.Random.Live } {
    let key = neotales.crypto.RsaPrivateKey.generate(2048u64)?
    let public = key.public_key()
    let sig_pss = key.sign_pss_sha256(b"hello blood")?
    assert public.verify_pss_sha256(b"hello blood", sig_pss)
}
```

`RsaPrivateKey.generate` accepts only 2048, 3072, or 4096 bits. PKCS#1 v1.5 variants exist for SHA-256, SHA-384, and SHA-512.

## ML-DSA signing

```blood
provide { std.sys.Random.Live } {
    let signing = neotales.crypto.MlDsaSigningKey.generate(.MlDsa65)?
    let verifying = signing.verifying_key()
    let signature = signing.sign(b"hello blood")
    assert verifying.verify(b"hello blood", signature)
    assert !verifying.verify(b"tampered", signature)
}
```

```blood
provide { std.sys.Random.Live } {
    let signing = neotales.crypto.MlDsaSigningKey.generate(.MlDsa44)?
    let verifying = signing.verifying_key()
    let signature = signing.sign_with_context(b"hello blood", b"app-context")?
    assert verifying.verify_with_context(b"hello blood", b"app-context", signature)
    assert !verifying.verify_with_context(b"hello blood", b"other-context", signature)
}
```

Parameter sets are `.MlDsa44`, `.MlDsa65`, and `.MlDsa87`. `from_seed(level, seed)` builds a signing key deterministically from a 32-byte seed for test vectors.

## ML-KEM key establishment

```blood
provide { std.sys.Random.Live } {
    let keypair = neotales.crypto.MlKemKeypair.generate(.MlKem768)?
    let (ciphertext, shared) = keypair.encapsulation_key().encapsulate()?
    let recovered = keypair.decapsulation_key().decapsulate(ciphertext.to_bytes())?
    assert neotales.crypto.MlKemSharedSecret.ct_eq(shared, recovered)
}
```

```blood
provide { std.sys.Random.Live } {
    let keypair = neotales.crypto.MlKemKeypair.generate(.MlKem512)?
    let (ciphertext, shared) = keypair.encapsulation_key().encapsulate()?
    let recovered = keypair.decapsulation_key().decapsulate(ciphertext.to_bytes())?
    assert neotales.crypto.MlKemSharedSecret.ct_eq(shared, recovered)
    let big = neotales.crypto.MlKemKeypair.generate(.MlKem1024)?
    assert big.param().ek_len() == 1568u64
}
```

`MlKemParam` values are `.MlKem512`, `.MlKem768`, and `.MlKem1024`. Decapsulation keys and shared secrets are wiped with `wipe()` and checked with `is_wiped()`.

## X-Wing hybrid key establishment

```blood
provide { std.sys.Random.Live } {
    let (seed, public_key) = neotales.crypto.xwing_generate_keypair()?
    let (ciphertext, shared) = neotales.crypto.xwing_encapsulate(public_key)?
    assert std.crypto.ct_eq(neotales.crypto.xwing_decapsulate(seed, ciphertext)?, shared)
}
```

Seed, public key, ciphertext, and shared-secret lengths are `XWING_SEED_LEN` (32), `XWING_PUBLIC_KEY_LEN` (1216), `XWING_CIPHERTEXT_LEN` (1120), and `XWING_SHARED_SECRET_LEN` (32).

## HPKE base mode

```blood
provide { std.sys.Random.Live } {
    let (secret_key, public_key) = neotales.crypto.hpke_derive_keypair(.DhkemX25519HkdfSha256, [7u8; 32])?
    let (encapsulated, ciphertext) = neotales.crypto.hpke_seal_base(.DhkemX25519HkdfSha256, .HkdfSha256, .Aes256Gcm, public_key, b"info", b"aad", b"hello hpke")?
    let recovered = neotales.crypto.hpke_open_base(.DhkemX25519HkdfSha256, .HkdfSha256, .Aes256Gcm, encapsulated, secret_key, b"info", b"aad", ciphertext)?
    assert std.crypto.ct_eq(recovered, b"hello hpke")
}
```

```blood
provide { std.sys.Random.Live } {
    let (secret_key, public_key) = neotales.crypto.hpke_derive_keypair(.XWing, [7u8; 32])?
    let (enc, sender) = neotales.crypto.hpke_setup_base_s(.XWing, .HkdfSha256, .ChaCha20Poly1305, public_key, b"info")?
    let ciphertext = sender.seal(b"aad", b"hello hpke")?
    let receiver = neotales.crypto.hpke_setup_base_r(.XWing, .HkdfSha256, .ChaCha20Poly1305, enc, secret_key, b"info")?
    assert std.crypto.ct_eq(receiver.open(b"aad", ciphertext)?, b"hello hpke")
    let exported_sender = sender.export(b"exporter", 32u64)?
    let exported_receiver = receiver.export(b"exporter", 32u64)?
    assert std.crypto.ct_eq(exported_sender, exported_receiver)
}
```

KEMs are `.DhkemX25519HkdfSha256` (0x0020) and `.XWing` (0x647a). The KDF is `.HkdfSha256`. AEADs are `.Aes256Gcm`, `.ChaCha20Poly1305`, and `.ExportOnly`. With `ExportOnly`, `seal` on the sender context fails; use `export` on both contexts instead.

## SHAKE output

```blood
let one_shot = neotales.crypto.shake256(b"hello blood", 32u64)
assert one_shot.len() == 32u64
let mut digest = neotales.crypto.Shake128.new()
digest.update(b"hello ")
digest.update(b"blood")
digest.finalize()
let streamed = digest.squeeze_vec(32u64)
assert streamed.len() == 32u64
digest.wipe()
```

`shake128(data, out_len)` and `shake256(data, out_len)` are one-shot helpers. The streaming types support `squeeze` into a caller buffer, `fork`, `is_squeezing`, and `is_wiped`.

## Blowfish (legacy data only)

```blood
let key = [0u8; 8]
let block = [0u8; 8]
let cipher = neotales.crypto.Blowfish.new(key)?
let encrypted = cipher.encrypt_block(block)
assert cipher.decrypt_block(encrypted) == block
cipher.wipe()
```

Do not use Blowfish for new designs. It is present for legacy ciphertext.

## Shamir secret sharing

```blood
provide { std.sys.Random.Live } {
    let secret: Vec<u8> = std.bytes.of_str("correct horse")
    let shares = neotales.crypto.shamir_split(secret.clone(), 3u8, 5u8)?
    let subset = [shares[4].clone(), shares[1].clone(), shares[3].clone()]
    assert std.crypto.ct_eq(neotales.crypto.shamir_combine(subset)?, secret)
}
```

```blood
provide { std.sys.Random.Live } {
    let secret: Vec<u8> = std.bytes.of_str("correct horse")
    let shares = neotales.crypto.shamir_split(secret.clone(), 2u8, 3u8)?
    assert shares[0].threshold == 2u8 && shares[0].total == 3u8
    let recovered = neotales.crypto.shamir_combine([shares[2].clone(), shares[0].clone()])?
    assert std.crypto.ct_eq(recovered, secret)
    for mut share in shares { share.wipe() }
}
```

`shamir_split_with_coeffs(secret, threshold, total, coeffs)` takes explicit coefficients for test vectors. The GF(256) arithmetic is constant-time.

## HOTP, TOTP, and otpauth URIs

```blood
let secret: Vec<u8> = std.bytes.of_str("12345678901234567890")
assert neotales.crypto.hotp(secret.clone(), 0u64, 6u32, .Sha1)? == "755224"
let code = neotales.crypto.totp_at(secret.clone(), 59u64, 30u64, 8u32, .Sha1)?
assert code.code == "94287082"
assert neotales.crypto.verify_totp_at(secret.clone(), code.code, 59u64, 30u64, 8u32, .Sha1, 1u64)?
```

```blood
let parsed = neotales.crypto.OtpAuthUri.parse("otpauth://totp/label?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ")?
assert neotales.crypto.OtpAuthUri.parse(neotales.crypto.OtpAuthUri.format(parsed)?)? == parsed
assert parsed.kind == .Totp
```

Algorithms are `OtpAlgorithm.Sha1`, `.Sha256`, and `.Sha512`. Digits are 6 to 8. `verify_totp_at` skew is capped at `TOTP_MAX_SKEW_STEPS` (10 steps). Wipe `OtpAuthUri` values with `wipe()` when done, because `secret` is secret material.
