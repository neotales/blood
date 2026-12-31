# Recipes

Pasteable Blood 0.0.28 snippets for `neotales.age`. Blood is pre-alpha and its crypto is unaudited; do not use this package to protect production secrets. Encryption needs `std.sys.Random`; the snippets use `std.sys.Random.Fixed` inside `test` blocks for determinism, and applications should provide `std.sys.Random.Live` instead. Errors are `AgeError`.

## X25519 encrypt and decrypt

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

## Parse recipients and identities from strings

```blood
test "age string forms" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.X25519Identity.generate()?
        let recipient_text = identity.to_public().to_str()?
        let identity_text = identity.to_str()?
        let recipient = neotales.age.Recipient.from_str(recipient_text)?
        let parsed = neotales.age.Identity.from_str(identity_text)?
        let ciphertext: Vec<u8> = neotales.age.encrypt([recipient], std.bytes.of_str("hello age"))?
        assert neotales.age.decrypt([parsed], ciphertext)? == std.bytes.of_str("hello age")
    }
}
```

Enum-level parsing dispatches on the string form, so X25519, post-quantum hybrid, and SSH lines all go through `Recipient.from_str` / `Identity.from_str`. `parse_recipient_file` and `parse_identity_file` read multi-line files the same way.

## Post-quantum hybrid recipient (mlkem768x25519)

Recipients encode as `age1pq1...`; identities as `AGE-SECRET-KEY-PQ-1...`.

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

```blood
test "age pq recipient string" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.MlKem768X25519Identity.generate()?
        let text = identity.to_public().to_str()?
        assert text.starts_with("age1pq1")
        let recipient = neotales.age.Recipient.from_str(text)?
        let ciphertext: Vec<u8> = neotales.age.encrypt([recipient], std.bytes.of_str("hello pq"))?
        assert neotales.age.decrypt([.MlKem768X25519(identity)], ciphertext)? == std.bytes.of_str("hello pq")
    }
}
```

A file can carry both an X25519 stanza and a hybrid stanza. Either identity alone then decrypts it:

```blood
test "age mixed x25519 and pq" {
    provide { std.sys.Random.Fixed } {
        let x_identity = neotales.age.X25519Identity.generate()?
        let pq_identity = neotales.age.MlKem768X25519Identity.generate()?
        let message: Vec<u8> = std.bytes.of_str("either identity works")
        let encrypted: Vec<u8> = neotales.age.encrypt(
            [.MlKem768X25519(pq_identity.to_public()), .X25519(x_identity.to_public())], message.clone())?
        assert neotales.age.decrypt([.MlKem768X25519(pq_identity.clone())], encrypted.clone())? == message
        assert neotales.age.decrypt([.X25519(x_identity)], encrypted)? == message
    }
}
```

## Passphrase (scrypt) encryption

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

```blood
test "age passphrase defaults and caps" {
    provide { std.sys.Random.Fixed } {
        let message: Vec<u8> = std.bytes.of_str("secret")
        let encrypted: Vec<u8> = neotales.age.encrypt_with_passphrase("correct horse", message.clone())?
        assert neotales.age.decrypt_with_passphrase("correct horse", encrypted.clone())? == message
        assert neotales.age.decrypt_with_passphrase_max_work_factor(
            "correct horse", 20u64, encrypted)? == message
    }
}
```

Work factors are validated against `MIN_SCRYPT_WORK_FACTOR` (1) and `MAX_SCRYPT_WORK_FACTOR` (30) on encrypt. Decryption rejects a stanza whose work factor exceeds the identity cap (default `DEFAULT_MAX_SCRYPT_WORK_FACTOR`, 20) before any derivation. Passphrase-encrypted files cannot mix scrypt and other recipient stanzas: `encrypt` fails with `MixedScrypt`, and `decrypt` rejects mixed files.

## SSH recipients and identities

Encrypt to an `ssh-ed25519` recipient from an authorized_keys line, then decrypt with the matching private key parsed from PEM text:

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

```blood
test "age ssh recipient from line" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.SshEd25519Identity.from_seed([7u8; 32])?
        let line = identity.to_public().to_str()
        let recipient = neotales.age.ssh_recipient_from_line(line)?
        let encrypted: Vec<u8> = neotales.age.encrypt([recipient], std.bytes.of_str("from line"))?
        assert neotales.age.decrypt([.SshEd25519(identity)], encrypted)? == std.bytes.of_str("from line")
    }
}
```

For RSA keys, build identities with `SshRsaIdentity.from_components(n, e, d)` or `from_components_crt(...)`, parse recipients with `SshRsaRecipient.from_str(line)`, and parse private keys from text with `SshRsaIdentity.from_str(pem)` (OpenSSH, PKCS#1, PKCS#8). For encrypted OpenSSH keys, use `ssh_identity_from_encrypted_pem(pem, passphrase)`; the bcrypt round count is capped at 4096. `parse_identity_file` loads every identity in a file, including SSH key blocks.

## Streaming payload encryption (64 KiB chunks)

The streaming types take a file key and nonce directly and are cross-compatible with `encrypt_payload` / `decrypt_payload`. Chunk plaintext into 64 KiB pieces (`STREAM_CHUNK_SIZE`); only the last chunk may be short, and it must be marked final.

```blood
test "age streaming payload" {
    provide { std.sys.Random.Fixed } {
        let file_key: Vec<u8> = [1u8; 16]
        let nonce: Vec<u8> = [2u8; 16]
        let plain: Vec<u8> = std.bytes.of_str("streamed payload")
        let encryptor = neotales.age.StreamEncryptor.new(file_key.clone(), nonce.clone())?
        let out: std.bytes.Bytes = std.bytes.Bytes.with_capacity(16u64 + plain.len() + 64u64)
        out.push_bytes(encryptor.nonce())
        encryptor.encrypt_chunk(plain.clone(), true, mut out)?
        assert encryptor.is_finished()
        let payload: Vec<u8> = out.into_vec()
        assert neotales.age.decrypt_payload(file_key.clone(), payload.clone())? == plain
        let decryptor = neotales.age.StreamDecryptor.new(file_key.clone(), nonce.clone())?
        let plain_out: std.bytes.Bytes = std.bytes.Bytes.new()
        decryptor.decrypt_chunk(payload[16u64..payload.len()], true, mut plain_out)?
        assert plain_out.view_of() == plain.view_of()
    }
}
```

Larger inputs loop over full chunks first, then send the remainder as the final chunk. Encrypted chunk size is `STREAM_ENCRYPTED_CHUNK_SIZE` (65,552 bytes). Short non-final chunks, empty non-final chunks, and chunks after finish are rejected.

The whole-buffer equivalents need no manual chunking:

```blood
test "age payload helpers" {
    provide { std.sys.Random.Fixed } {
        let file_key: Vec<u8> = [3u8; 16]
        let plain: Vec<u8> = std.bytes.of_str("payload helpers")
        let encrypted: Vec<u8> = neotales.age.encrypt_payload(file_key.clone(), plain.clone())?
        assert neotales.age.decrypt_payload(file_key, encrypted)? == plain
    }
}
```

## ASCII armor

`encrypt_armored` returns text directly. `decrypt` accepts armored input without a separate decode step, with LF or CRLF endings.

```blood
test "age armored file" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.X25519Identity.generate()?
        let armored: str = neotales.age.encrypt_armored(
            [identity.to_public()], std.bytes.of_str("hello armor"))?
        assert armored.starts_with(neotales.age.ARMOR_BEGIN)
        assert neotales.age.decrypt([identity], std.bytes.of_str(armored))? == std.bytes.of_str("hello armor")
    }
}
```

For streamed armor, feed chunks of any size to `ArmorEncoder.encode_chunk` and close with `finish`; decode with `ArmorDecoder.decode_chunk(chunk, is_final, out)`.

```blood
test "age streaming armor" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.X25519Identity.generate()?
        let binary: Vec<u8> = neotales.age.encrypt([identity.to_public()], std.bytes.of_str("armor me"))?
        let encoder = neotales.age.ArmorEncoder.new()
        let out: std.bytes.Bytes = std.bytes.Bytes.with_capacity(10000u64)
        encoder.encode_chunk(binary.clone(), mut out)?
        encoder.finish(mut out)?
        let text: str = std.text.from_utf8_lossy(out.view_of())
        assert neotales.age.armor_decode(text)? == binary
        let decoder = neotales.age.ArmorDecoder.new()
        let back: std.bytes.Bytes = std.bytes.Bytes.new()
        decoder.decode_chunk(std.bytes.of_str(text), true, mut back)?
        assert back.view_of() == binary.view_of()
    }
}
```

Whole-buffer `armor_encode` / `armor_decode` / `armor_decode_bytes` reject trailing junk, a missing end line, short lines before the last line, and unpadded final lines. `starts_with_armor` is the cheap prefix check `decrypt` uses for auto-detection.

## Notes

- High-level APIs operate on whole buffers. Use `StreamEncryptor` / `StreamDecryptor` and the streaming armor types when payloads do not fit comfortably in memory.
- Errors are `AgeError` values. `AgeError.describe` gives secret-free text.
- Wipe identities and recipients with `wipe()` when finished. Describing a key never includes secret material.
