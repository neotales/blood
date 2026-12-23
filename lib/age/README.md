# neotales.age

A pure-Blood implementation of the [age](https://age-encryption.org) v1
file format (`age-encryption.org/v1`): X25519 and scrypt-passphrase
recipients, SSH `ssh-ed25519` and `ssh-rsa` recipients, the STREAM
payload encryption, strict ASCII armor, and whole-buffer
encrypt/decrypt APIs. It follows the reference implementation in
`rs/age` (MIT/Apache) byte-for-byte at the format level: files produced
here are intended to decrypt with the Go `age` CLI and vice versa. The
test suite pins this with official C2SP CCTV vectors and checked-in
Go/CLI fixture payloads copied from `rs/age` tests; it does not invoke
the Go `age` binary.

Written for Blood 0.0.19. No FFI; depends on `std.crypto`/`std.enc` and
`neotales.crypto` (PBKDF2-HMAC-SHA256 for scrypt, `BigUint` for RSA-OAEP
and the Edwards→Montgomery conversion).

> **Pre-alpha, unaudited.** Blood is pre-alpha with no compatibility
> guarantees before 1.0, and Blood's `std.crypto` (including
> ChaCha20-Poly1305, HKDF, and X25519) is unaudited. Do not use this
> package in production or for secrets exposed to timing or cache
> observers. Secret material is held in plain `Vec<u8>`/`[u8; 32]`
> values; `describe()` output and error messages never contain secret
> keys, passphrases, or file keys, but the values themselves are not
> wiped automatically — treat returned secret strings as sensitive.

## Install

This package lives at `lib/age` in the `neotales/blood` workspace:

```blood
Package {
    name: "neotales.age"
    deps: [
        Dep { name: "neotales.crypto" }
    ]
}
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/age`.
Call its items with the `neotales.age.` prefix, as in the examples below.
All source files declare `namespace neotales.age;`.

## Examples

Encryption needs the `std.sys.Random` service. In a real program the
root `provide`s the live OS-entropy layer; the snippets below provide
the deterministic `std.sys.Random.Fixed` double, as the test suite does.
Functions fail with `AgeError` (see "Errors" below); tests infer their
`fails` row, so `?` works directly inside a `test` block.

### 1. X25519 round trip

```blood
test "age round trip" {
    provide { std.sys.Random.Fixed } {
        let identity = neotales.age.X25519Identity.generate()?
        let secret_text: str = identity.to_str()?          // AGE-SECRET-KEY-1...
        let recipient_text: str = identity.to_public().to_str()?  // age1...

        let recipient = neotales.age.Recipient.from_str(recipient_text)?
        let ciphertext: Vec<u8> = neotales.age.encrypt(
            [recipient], std.bytes.of_str("hello age"))?

        let parsed = neotales.age.Identity.from_str(secret_text)?
        assert neotales.age.decrypt([parsed], ciphertext)?
            == std.bytes.of_str("hello age")
    }
}
```

`encrypt` takes a `Vec<Recipient>`; multiple recipients produce one
stanza each and any matching identity can decrypt. `decrypt`
auto-detects ASCII armor (below) and binary input.

### 2. Passphrase encryption (scrypt)

```blood
test "age passphrase" {
    provide { std.sys.Random.Fixed } {
        // Explicit low work factor keeps the example fast; the default
        // for encrypt_with_passphrase is 18 (log2 N).
        let ciphertext: Vec<u8> = neotales.age.encrypt_with_passphrase_work_factor(
            "correct horse battery staple", 10u64, std.bytes.of_str("secret"))?
        assert neotales.age.decrypt_with_passphrase(
            "correct horse battery staple", ciphertext)?
            == std.bytes.of_str("secret")
    }
}
```

A scrypt stanza must be the only stanza in a file: mixing a passphrase
recipient with any other recipient fails with `.MixedScrypt`, as does
decrypting a file whose header mixes stanzas. On decrypt, work factors
above the identity's maximum (default 20) are rejected with
`.ScryptWorkFactorTooLarge(n)` before any expensive derivation;
`Identity.with_max_scrypt_work_factor` adjusts the cap.

### 3. SSH recipients

```blood
test "age ssh" {
    provide { std.sys.Random.Fixed } {
        let recipient = neotales.age.Recipient.from_str(
            "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIB1t0ub2F9lTZ6t6m5yNsWfkMie4XDT+6H7SHJDdBPp3 dev@dev-atom")?
        let identity = neotales.age.Identity.from_str(SSH_ED25519_PRIVATE_PEM)?
        let ciphertext = neotales.age.encrypt([recipient], std.bytes.of_str("ssh"))?
        assert neotales.age.decrypt([identity], ciphertext)? == std.bytes.of_str("ssh")
    }
}
```

Supported SSH key forms:

- `ssh-ed25519` authorized_keys public lines (comments and leading
  options fields are tolerated), unencrypted OpenSSH private keys, and
  PKCS#8 Ed25519 PEMs.
- `ssh-rsa` authorized_keys public lines (modulus must be
  2048..=16384 bits), unencrypted OpenSSH private keys, and PKCS#1 /
  PKCS#8 RSA PEMs (unencrypted).

### 4. ASCII armor and identity files

```blood
let armored: str = neotales.age.encrypt_armored([recipient], plaintext)?
// -----BEGIN AGE ENCRYPTED FILE-----
// ...
// -----END AGE ENCRYPTED FILE-----
```

`decrypt` accepts armored or binary input interchangeably.
`parse_identity_file(text)` reads a native identity file: one
`AGE-SECRET-KEY-1...` per line (or multi-line SSH PEM blocks), ignoring
blank lines and `#` comment lines. Malformed lines fail with
`.InvalidIdentityLine(n)` naming the line, never its content.
`parse_recipient_file(text)` does the same for `age1...` keys and SSH
authorized_keys lines.

## API overview

| Area | Entry points |
| --- | --- |
| Errors | `AgeError` (enum), `AgeError.describe()` — secret-free messages |
| Bech32 | `bech32_encode`, `bech32_decode` → `Bech32Decoded` |
| X25519 | `X25519Identity.generate/from_str/to_str/to_public`, `X25519Recipient.from_str/to_str`, stanza wrap/unwrap |
| Scrypt | `scrypt(password, salt, log_n, r, p, dk_len)` (RFC 7914), `validate_work_factor`, `derive_scrypt_key`, `wrap_scrypt_stanza`, `unwrap_scrypt_stanzas`; constants `DEFAULT_SCRYPT_WORK_FACTOR = 18`, `DEFAULT_MAX_SCRYPT_WORK_FACTOR = 20`, range 1..=30 |
| SSH | `SshEd25519Recipient`, `SshRsaRecipient` (`from_str`, `to_str`), `SshEd25519Identity` (`from_str`, `to_public`, `from_seed`), `SshRsaIdentity` (`from_str`, `to_public`, `from_components`), `ed25519_public_to_x25519`, `ed25519_seed_to_x25519` |
| Header | `Stanza`, `ParsedHeader`, `build_header`, `parse_header`, `verify_header_mac` |
| STREAM | `encrypt_payload`, `decrypt_payload`, `stream_chunk_nonce` |
| Armor | `armor_encode`, `armor_decode`, `armor_decode_bytes`, `starts_with_armor` |
| High level | `Recipient` / `Identity` enums with `from_str`, `describe()`; `encrypt`, `encrypt_armored`, `decrypt`, `encrypt_with_passphrase`, `encrypt_with_passphrase_work_factor`, `decrypt_with_passphrase`, `parse_identity_file`, `parse_recipient_file` |

`Recipient.describe()` and `Identity.describe()` print only public
material: the `age1...` string for X25519, type plus 4-byte fingerprint
for SSH keys, and the work factor (never the passphrase) for scrypt.

## Format notes

- **Header.** `age-encryption.org/v1`, then recipient stanzas
  (`-> TYPE arg...` plus an unpadded-base64 body wrapped at 64 columns,
  final line strictly shorter than 64 columns with the mandatory empty
  line for exact multiples), then `--- <MAC>`. The MAC is
  HMAC-SHA256 under HKDF-SHA256(file key, salt empty, info `"header"`)
  over everything before it, compared in constant time. Padded base64,
  CR line endings, over-long body lines, empty/over-128 stanza
  arguments, and more than 1024 stanzas are rejected.
- **X25519 stanza.** Ephemeral share as the single argument;
  HKDF-SHA256(shared secret, salt = share ‖ recipient key, info
  `"age-encryption.org/v1/X25519"`) keys ChaCha20-Poly1305 (zero nonce,
  empty AAD) over the 16-byte file key. All-zero/low-order shared
  secrets are rejected on wrap and are fatal on unwrap.
- **scrypt stanza.** Arguments are the unpadded-base64 16-byte salt and
  the decimal work factor; the wrapping key is
  `scrypt(passphrase, "age-encryption.org/v1/scrypt" ‖ salt, log_n =
  work factor, r = 8, p = 1, 32 bytes)`, sealed as above. Work-factor
  parsing is strict (digits only, no leading zero, no overflow).
- **ssh-ed25519 stanza.** Arguments are the 4-byte SHA-256 tag of the
  SSH wire public key and the ephemeral share. The Ed25519 key is
  converted to Montgomery form (point validity and small-order points
  are rejected via the curve equation and canonical-`y` checks); the
  shared secret is tweaked with `HKDF-SHA256(ε, salt = wire key, info =
  "age-encryption.org/v1/ssh-ed25519")` applied as an X25519 scalar,
  then the usual HKDF with the same label produces the wrapping key.
- **ssh-rsa stanza.** The single argument is the 4-byte key tag; the
  body is RSA-OAEP-SHA256 (MGF1-SHA-256, label
  `"age-encryption.org/v1/ssh-rsa"`) of the file key. Keys under 2048
  bits (or with even/tiny/oversized exponents) are rejected.
- **STREAM payload.** 16-byte random nonce, then 64 KiB plaintext
  chunks under HKDF-SHA256(file key, salt = nonce, info `"payload"`).
  Chunk nonce = 11-byte big-endian counter ‖ final-flag byte. Empty
  plaintext is one empty final chunk; an empty chunk after a non-empty
  one, truncation, tampering, and trailing data are all rejected.
- **Armor.** Standard padded base64 at 64 columns between
  `-----BEGIN/END AGE ENCRYPTED FILE-----` markers. CRLF input and
  bounded surrounding whitespace are accepted; malformed markers,
  over-long/empty lines, non-canonical base64, a short non-final line,
  and trailing junk are rejected.

The high-level API is whole-buffer (`Vec<u8>` in, `Vec<u8>` out);
there are no streaming reader/writer types yet.

## Deferred features

Explicitly **not** implemented, by design for this package:

- **age plugins** (`age1name1...` recipients/identities and the plugin
  client protocol) — unknown plugin stanzas fail as no-matching-identity.
- **ML-KEM-768 + X25519 hybrid (post-quantum) recipients**
  (`age1pq1...`, `mlkem768x25519` stanzas) and the tagged
  `age1tag1...` / `age1tagpq1...` P-256 HPKE recipients, including
  YubiKey PIV support. Files using them cannot be decrypted here.
- **Encrypted SSH private keys**: OpenSSH keys with a passphrase
  (`aes256-ctr`/`aes256-cbc` + bcrypt KDF) and legacy PEM encryption
  (`Proc-Type: 4,ENCRYPTED` / DEK-Info) fail with `.Unsupported`.
  Only unencrypted keys are accepted.
- Streaming file APIs, header inspection/classification helpers, and
  detached-header APIs from the reference implementation.

## Tests

`src/age_tests.blood` (31 tests) covers: BIP-0173 valid/invalid Bech32
vectors; C2SP CCTV known-answer vectors (`x25519`, `scrypt`,
`stream_empty_payload`, `armor_x25519`, `x25519_multiple_recipients`,
`x25519_low_order`, `hmac_bad`, `scrypt_and_x25519`); Go age CLI and age
CLI fixtures from `rs/age`; RFC 7914 scrypt KATs; X25519 round trips,
multi-recipient, wrong-identity and low-order rejection; passphrase
round trip, wrong passphrase, empty passphrase, work-factor bounds and
the max-work-factor guard; STREAM empty/exact-64 KiB/multi-chunk
boundaries, truncation, tampering, trailing data, and forged
empty-final-chunk rejection; armor round trip, CRLF acceptance, and
malformed-armor rejection; header MAC tampering and padded-MAC
rejection; `ssh-ed25519` (OpenSSH + PKCS#8) and `ssh-rsa` (PKCS#1 +
PKCS#8) round trips, undersized-RSA rejection, and Edwards→Montgomery
conversion agreement; identity-file parsing (comments, blanks, PEM
blocks, bad lines); and secret redaction in `describe()` and errors.

Vector provenance is annotated at each test. CCTV vectors are
0BSD/CC0 (C2SP/CCTV); the Go/CLI and SSH-Ed25519 fixtures come from
`rs/age` (MIT/Apache); the RSA PEMs are throwaway 2048-bit test keys
generated for this suite (not secrets — do not reuse them).

Run the gates from the workspace root:

```sh
blood test lib/age
blood check
blood lint
```
