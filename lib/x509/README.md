# x509

Classical X.509 PKI for Blood: issue and inspect Ed25519, ECDSA P-256, and
ECDSA P-384 certificates, PKCS#10 certificate signing requests, X.509 v2
CRLs, encrypted PKCS#8 private keys, and PKCS#12 (PFX) bundles, plus
OpenSSH public-key conversion.

Built on the workspace `asn1` (strict DER/PEM) and `crypto` (AES-CBC,
PBKDF2, P-256/P-384) packages and the `std.crypto` Ed25519/SHA-2 primitives.
It is a port of the classical subset of `neotales-x509` (the Rust crate in
`~/work/rs/x509`); RSA, ML-DSA, and other post-quantum algorithms are not
included.

> **Pre-alpha and unaudited.** Blood is pre-alpha with no compatibility
> guarantees before 1.0, and this package — like Blood's crypto and TLS
> packages — has not been security audited, and must not be used in
> production.

## Install

This package lives at `lib/x509` in the `neotales/blood` workspace:

```blood
Package { name: "x509" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/x509`.
It depends on `asn1` and `crypto`.

Key generation and signing operations need `{ std.sys.Random }`;
most operations fail with `X509Error`. In tests, provide
`std.sys.Random.Fixed` for deterministic keys; on a host, provide
`std.sys.Host`.

## Examples

**Generate a key, sign, and verify — all three algorithms.**
`sign` returns raw Ed25519 signatures and DER `Ecdsa-Sig-Value`
signatures for ECDSA; `verify` returns `false` (not a failure) for
a bad signature:

```blood
test "keys" {
    provide { std.sys.Random.Fixed } {
        let ed = PrivateKey.generate_ed25519()?
        assert ed.algorithm() == KeyAlgorithm.Ed25519
        let sig = ed.sign(b"hello")?
        assert ed.public_key().verify(b"hello", sig)
        assert !ed.public_key().verify(b"other", sig)

        let p256 = PrivateKey.generate_p256()?
        assert p256.public_key().verify(b"hello", p256.sign(b"hello")?)
        let p384 = PrivateKey.generate_p384()?
        assert p384.algorithm() == KeyAlgorithm.EcdsaP384

        // Round-trip through PKCS#8 and SPKI (DER or PEM).
        let back = PrivateKey.from_pkcs8_der(ed.to_pkcs8_der()?)?
        assert back.public_key().same_key(ed.public_key())
        let spki_pem = ed.public_key().to_spki_pem()?
        assert PublicKey.from_spki_pem(spki_pem)?.same_key(ed.public_key())
    }
}
```

**Build a complete three-tier hierarchy** — Ed25519 root →
P-256 intermediate (`path_len` 0, so it can issue end-entity
certificates but no sub-CAs) → P-384 TLS server leaf — then
serialize the chain as PEM, parse it back, and verify each link's
signature. (`Issuer.new` refuses a key that does not match a CA
certificate with `keyCertSign`.)

```blood
test "three tier hierarchy" {
    provide { std.sys.Random.Fixed } {
        let validity = Validity.new(
            UtcTime.new(2026, 1, 1, 0, 0, 0)?,
            UtcTime.new(2030, 1, 1, 0, 0, 0)?,
        )?

        // Tier 1: self-signed Ed25519 root CA.
        let root_key = PrivateKey.generate_ed25519()?
        let root = CertificateBuilder.root_ca(
            DistinguishedName.new().common_name("Example Root"),
            validity,
        ).self_sign(root_key)?
        root.verify_signature_with(root_key.public_key())?
        assert root.is_ca()
        let root_issuer = Issuer.new(root.clone(), move root_key)?

        // Tier 2: P-256 intermediate CA issued by the root.
        let inter_key = PrivateKey.generate_p256()?
        let inter = root_issuer.issue(
            CertificateBuilder.intermediate_ca(
                DistinguishedName.new().common_name("Example Intermediate"),
                validity,
                .Some(0u64),
            ),
            inter_key.public_key(),
        )?
        inter.verify_signature_with(root_issuer.public_key())?
        assert inter.is_ca()
        assert inter.path_len() == .Some(0u64)
        assert inter.issuer()?.common_name_value() == .Some("Example Root")
        let inter_issuer = Issuer.new(inter.clone(), move inter_key)?

        // Tier 3: P-384 TLS server leaf issued by the intermediate.
        let leaf_key = PrivateKey.generate_p384()?
        let leaf = inter_issuer.issue(
            CertificateBuilder.tls_server(
                DistinguishedName.new().common_name("service.example"),
                [SubjectAltName.Dns("service.example"), SubjectAltName.Ip4([127u8, 0u8, 0u8, 1u8])],
                validity,
            ),
            leaf_key.public_key(),
        )?
        leaf.verify_signature_with(inter_issuer.public_key())?
        assert !leaf.is_ca()
        assert leaf.issuer()?.common_name_value() == .Some("Example Intermediate")
        assert leaf.extended_key_usage() == [ExtendedKeyUsage.ServerAuth]

        // Serialize leaf + intermediate + root as a PEM chain and
        // parse it back; verify the reparsed links again.
        let chain = CertificateChain.new([leaf.clone(), inter.clone(), root.clone()])?
        let reparsed = CertificateChain.from_pem(chain.to_pem())?
        assert reparsed.certs().len() == 3u64
        assert reparsed.certs()[0].serial() == leaf.serial()
        assert reparsed.certs()[1].serial() == inter.serial()
        assert reparsed.certs()[2].serial() == root.serial()
        reparsed.certs()[2].verify_signature_with(reparsed.certs()[2].public_key()?)?
        reparsed.certs()[1].verify_signature_with(reparsed.certs()[2].public_key()?)?
        reparsed.certs()[0].verify_signature_with(reparsed.certs()[1].public_key()?)?
    }
}
```

Each `verify_signature_with` checks one signature only — it is
not RFC 5280 path validation, trust-anchor checking, hostname
matching, or revocation checking.

**Fulfil a CSR** (continuing the hierarchy test above, with
`root_issuer` and `validity` in scope). `RequestBuilder.sign`
proves possession of the subject key; `Issuer.issue_request`
re-verifies that proof and issues only the approved profile:

```blood
let client_key = PrivateKey.generate_p256()?
let csr = RequestBuilder.new(
    DistinguishedName.new().common_name("client.example"),
).add_san(SubjectAltName.Dns("client.example")).sign(client_key)?
csr.verify_signature()?
let issued = root_issuer.issue_request(
    csr,
    CertificateBuilder.tls_client(
        DistinguishedName.new().common_name("client.example"),
        [SubjectAltName.Dns("client.example")],
        validity,
    ),
)?
assert issued.public_key()?.same_key(client_key.public_key())
```

**Revoke a certificate (CRL v2)** — continuing the hierarchy above.
`Validity.contains(t)` checks whether a time falls inside a
certificate's window:

```blood
let t_start = UtcTime.new(2026, 1, 1, 0, 0, 0)?
let t_end = UtcTime.new(2030, 1, 1, 0, 0, 0)?
let crl = CrlBuilder.new(t_start).next_update(t_end)
    .revoke(leaf.serial(), t_start)
    .sign(root_issuer)?
crl.verify_signature_with(root_issuer.public_key())?
assert crl.revoked_certificates()[0].serial == leaf.serial()
```

**Encrypt a private key at rest (PKCS#8).** Export is PBES2
(PBKDF2-HMAC-SHA256 + AES-256-CBC, `ENCRYPTED_PKCS8_ITERATIONS`
= 100,000 iterations by default; the `*_with_iterations` forms
take an explicit count). Import also accepts PBKDF2-HMAC-SHA-512
and AES-128-CBC, so OpenSSL output (`openssl pkcs8 -topk8`) loads.
A wrong passphrase fails with `X509Error`:

```blood
test "encrypted pkcs8" {
    provide { std.sys.Random.Fixed } {
        let key = PrivateKey.generate_ed25519()?
        let pem = key.to_encrypted_pkcs8_pem_with_iterations("test-passphrase", 2048u32)?
        let back = PrivateKey.from_encrypted_pkcs8_pem(pem, "test-passphrase")?
        assert back.public_key().same_key(key.public_key())
        let wrong = try PrivateKey.from_encrypted_pkcs8_pem(pem, "wrong-passphrase")
        assert wrong.is_err()
    }
}
```

**Bundle a leaf + chain as PKCS#12, and export OpenSSH keys**
(continuing the hierarchy; `leaf_key` is the leaf's P-384 key):

```blood
let pfx = Pkcs12Builder.new(leaf.clone(), move leaf_key)?
    .chain([inter.clone(), root.clone()])
    .friendly_name("service.example")
    .build("change-me-passphrase")?
let line = leaf.public_key()?.to_openssh("service.example")
assert line.starts_with("ecdsa-sha2-nistp384 ")
let cert_line = cert_der_to_authorized_key(leaf.to_der(), "comment")?
```

`Pkcs12Builder.new` fails if the key does not match the leaf
certificate. The PFX uses PBES2 (PBKDF2-HMAC-SHA256 +
AES-256-CBC, `PKCS12_ITERATIONS` iterations) safes and an
HMAC-SHA256 MacData under the passphrase.

## API overview

- **Keys** (`keys.blood`): `PrivateKey.generate_ed25519()` /
  `generate_p256()` / `generate_p384()` / `generate(alg)` (each
  `needs { std.sys.Random }`, `fails { X509Error }`);
  `algorithm()`, `public_key()`, `sign(msg)`, `wipe()`;
  PKCS#8 DER/PEM (`from_pkcs8_der`, `to_pkcs8_pem`, …) and
  encrypted PKCS#8 (`to_encrypted_pkcs8_der` / `_pem`,
  `*_with_iterations`, `from_encrypted_pkcs8_der` / `_pem`,
  `ENCRYPTED_PKCS8_ITERATIONS`). `PublicKey`:
  `verify(msg, sig) -> bool`, SPKI DER/PEM round-trips,
  `same_key(other)`, `key_id_sha256()`.
- **Names and time** (`name.blood`): `DistinguishedName.new()`
  with `common_name`, `organization`, `organizational_unit`,
  `country`, `state`/`state_or_province`, `locality`, generic
  `attribute(oid, value)`; readers `common_name_value()`,
  `organization_value()`, `values_for_oid(oid)`, DER encode/decode.
  `Validity.new(not_before, not_after)` fails
  `X509Error.InvalidValidity` if reversed; `Validity.contains(t)`
  tests membership. Build times with the validated
  `UtcTime.new(year, month, day, hour, minute, second)` (fails
  `InvalidValidity` on out-of-range components), or with a struct
  literal — the fields `year, month, day, hour, minute, second`
  are public (`UtcTime.is_valid(t)` checks a literal).
- **Certificates** (`certificate.blood`, `extensions.blood`):
  `CertificateBuilder.root_ca` / `intermediate_ca` /
  `tls_server` / `tls_client`, plus `new(subject, validity)`,
  `with_serial(bytes)`, `add_san(san)`, `with_key_usage(ku)`,
  `with_extended_key_usage(ekus)`, and `.self_sign(key)` on a
  builder. `Issuer.new(cert, key)`, `Issuer.public_key()`,
  `Issuer.certificate()`, `Issuer.issue(profile, subject_key)`,
  `Issuer.issue_request(csr, approved)`. `Certificate` inspection:
  `version()`, `serial()` / `serial_number()`, `subject()`,
  `issuer()`, `validity()`, `public_key()`, `sans()`, `is_ca()`,
  `path_len()`, `basic_constraints()`, `key_usage()`,
  `extended_key_usage()`, `subject_key_identifier()`,
  `authority_key_identifier()`, DER/PEM round-trips.
  `CertificateChain.new(certs)`, `from_pem`, `to_pem`, `certs()`.
  SANs: `SubjectAltName.Dns`, `.Ip4([u8; 4])`, `.Ip6([u8; 16])`,
  `.Email`, `.Uri`. EKUs: `ServerAuth`, `ClientAuth`,
  `CodeSigning`, `EmailProtection`.
- **CSRs** (`request.blood`): `RequestBuilder.new(subject)` with
  `add_san` / `san`, `with_key_usage`, `with_extended_key_usage`,
  then `.sign(key)`; `CertificateRequest.from_der` / `from_pem`,
  `verify_signature()`, `subject()`, `public_key()`, `sans()`.
- **CRLs** (`crl.blood`): `CrlBuilder.new(this_update)` with
  `next_update(t)`, `revoke(serial, date)`, `add_revoked(entry)`,
  `.sign(issuer)` (or `Issuer.issue_crl(issuer, builder)`);
  `CertificateRevocationList` with `verify_signature_with`,
  `issuer()`, `this_update()`, `next_update()`,
  `revoked_certificates()` (`RevokedCertificate { serial,
  revocation_date }`), DER/PEM round-trips.
- **PKCS#12** (`pkcs12.blood`): `Pkcs12Builder.new(cert, key)`
  with `chain(certs)`, `friendly_name(name)`, `build(passphrase)`
  → PFX DER; `PKCS12_ITERATIONS`.
- **OpenSSH** (`ssh.blood`): `PublicKey.to_openssh(comment)` →
  `ssh-ed25519` / `ecdsa-sha2-nistp256` / `ecdsa-sha2-nistp384`
  authorized-keys lines; `cert_der_to_authorized_key(der,
  comment)` extracts the subject key from a certificate.

`verify_signature_with` checks one signature only — it is not
RFC 5280 path validation, trust-anchor checking, hostname
matching, or revocation checking.

`X509Error`: `Asn1(asn1.Asn1Error)`, `Crypto`, `InvalidKey`,
`InvalidCertificate`, `InvalidSignature`, `InvalidRequest`,
`InvalidCrl`, `InvalidValidity`, `InvalidSan`, `InvalidPkcs12`,
`UnsupportedAlgorithm`, `RandomError`.

## Tests

```sh
blood test lib/x509
blood check
blood lint
```

## Licence

MIT (see repository `LICENSE.md`).
