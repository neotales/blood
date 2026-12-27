# neotales.age

Encrypt and decrypt age v1 files with X25519, a post-quantum hybrid recipient, scrypt passphrases, and SSH keys.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/age --name neotales.age
```

Blood is pre-alpha and its crypto is unaudited. Do not use this package to protect production secrets. No FFI; dependencies are declared by the package manifest.

## What you can do

**Encrypt and decrypt complete age files.** 🔐 Encryption needs `std.sys.Random`; use the live OS entropy layer in an application. Errors are `AgeError`.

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

**Seal a file with a passphrase.** 🗝️ The scrypt work factor is validated on encrypt (1 to 30, default 18) and capped on decrypt (default maximum 20), so a hostile file cannot force expensive derivation. Passphrase files cannot mix scrypt and other recipient stanzas.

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

**Use the post-quantum hybrid recipient.** 🧪 `mlkem768x25519` recipients encode as `age1pq1...` and combine ML-KEM-768 with X25519. A file can carry both an X25519 stanza and a hybrid stanza. Either identity alone then decrypts it.

```blood
test "age pq hybrid" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.MlKem768X25519Identity.generate()?
        let recipient = identity.to_public()
        let ciphertext: Vec<u8> = neotales.age.encrypt(
            [.MlKem768X25519(recipient)], std.bytes.of_str("pq hybrid payload"))?
        assert neotales.age.decrypt(
            [.MlKem768X25519(identity)], ciphertext)? == std.bytes.of_str("pq hybrid payload")
    }
}
```

**Encrypt to an SSH key.** 🔑 `ssh-ed25519` and `ssh-rsa` recipients parse from authorized_keys lines, and identities parse from OpenSSH, PKCS#8, and PKCS#1 PEM text, including encrypted OpenSSH keys.

```blood
test "age ssh ed25519" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.SshEd25519Identity.from_seed([42u8; 32])?
        let recipient: neotales.age.Recipient = .SshEd25519(identity.to_public())
        let encrypted: Vec<u8> = neotales.age.encrypt([recipient], std.bytes.of_str("ed25519 recipient"))?
        assert neotales.age.decrypt([.SshEd25519(identity)], encrypted)? == std.bytes.of_str("ed25519 recipient")
    }
}
```

**Stream large payloads and armor.** 🌊 `StreamEncryptor` / `StreamDecryptor` chunk payloads at 64 KiB, and `ArmorEncoder` / `ArmorDecoder` handle the ASCII armor incrementally. `encrypt_armored` returns text directly, and `decrypt` accepts armored input without a separate decode step.

```blood
test "age armored file" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.X25519Identity.generate()?
        let armored: str = neotales.age.encrypt_armored(
            [identity.to_public()], std.bytes.of_str("hello armor"))?
        assert neotales.age.decrypt([identity], std.bytes.of_str(armored))? == std.bytes.of_str("hello armor")
    }
}
```

**Read the deep-dive docs.** 📚 [Formats and capabilities](docs/formats-and-capabilities.md) covers stanzas, work-factor limits, SSH key handling, streaming, and armor. [Recipes](docs/recipes.md) has pasteable Blood snippets for every recipient type.

## Licence

[MIT](../../LICENSE.md)
