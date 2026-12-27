# neotales.age

Encrypt and decrypt age v1 files using X25519, scrypt-passphrase, and supported SSH recipients.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/age --name neotales.age
```

No FFI; dependencies are declared by the package manifest.

## What you can do

- 🔐 Encrypt and decrypt complete age files.
- 🗝️ Parse identity and recipient files.

## Examples

Encryption needs `std.sys.Random`; use the live OS entropy layer in an application. Errors are `AgeError`.

```blood
test "age round trip" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.X25519Identity.generate()?
        let recipient = identity.to_public()
        let ciphertext: Vec<u8> = neotales.age.encrypt(
            [recipient], std.bytes.of_str("hello age"))?
        assert neotales.age.decrypt([identity], ciphertext)? == std.bytes.of_str("hello age")
    }
}
```

```blood
test "age passphrase" {
    provide { std.sys.Random.Fixed } {
        let ciphertext: Vec<u8> = neotales.age.encrypt_with_passphrase_work_factor(
            "correct horse battery staple", 10u64, std.bytes.of_str("secret"))?
        assert neotales.age.decrypt_with_passphrase(
            "correct horse battery staple", ciphertext)? == std.bytes.of_str("secret")
    }
}
```

Passphrase-encrypted files cannot mix scrypt and other recipient stanzas. Decryption rejects work factors above the identity's configured maximum before derivation. High-level APIs operate on whole buffers, not streams.

## Licence

Licensed under [MIT](../../LICENSE.md).
