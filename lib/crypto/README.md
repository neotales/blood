# neotales.crypto

Pure Blood AES, PBKDF2, bcrypt_pbkdf, SHAKE, ECDSA, RSA, and ML-DSA primitives built only on Blood `std`.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/crypto --name neotales.crypto
```

Blood and this package are pre-alpha and unaudited. Do not use this package in production or for secrets exposed to timing or cache observers. Nothing here is constant-time, and CBC and CTR modes provide no integrity on their own.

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

## Licence

[MIT](../../LICENSE.md)
