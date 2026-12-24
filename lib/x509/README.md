# neotales.x509

X.509 PKI for Blood: issue and inspect Ed25519, ECDSA P-256/P-384/P-521,
RSA, and post-quantum ML-DSA-44/65/87 (RFC 9881) certificates, PKCS#10
certificate signing requests, X.509 v2 CRLs, encrypted PKCS#8 private
keys, PKCS#12 (PFX) bundles, `openssh-key-v1` private keys (plain and
bcrypt + AES-256-CTR encrypted), and OpenSSH certificates
(`ssh-ed25519-cert-v01@openssh.com`, `ecdsa-sha2-nistp*-cert-v01@openssh.com`,
`ssh-rsa-cert-v01@openssh.com` (with `rsa-sha2-256` as the signature algorithm), `ssh-mldsa44-cert-v01@openssh.com`, …).

Built on the workspace `neotales.asn1` (strict DER/PEM) and `neotales.crypto` (AES-CBC/CTR,
PBKDF2, bcrypt_pbkdf, P-256/P-384/P-521, RSA, ML-DSA) packages and the
`std.crypto` Ed25519/SHA-2 primitives. It is a port of `neotales-x509`
(the Rust crate in `~/work/rs/x509`). Issuer and subject keys of any
supported algorithm can be mixed freely: an ML-DSA-65 root can issue an
RSA leaf, a P-521 intermediate can sign an Ed25519 leaf, and so on.
RSA signatures are PKCS#1 v1.5 with SHA-256 (SHA-384/SHA-512
certificates from other tools also verify); ECDSA uses the
curve-appropriate hash (P-521 with SHA-512); ML-DSA is pure ML-DSA
with an empty context.

> **Pre-alpha and unaudited.** Blood is pre-alpha with no compatibility
> guarantees before 1.0, and this package — like Blood's crypto and TLS
> packages — has not been security audited, and must not be used in
> production.

## Install

This package lives at `lib/x509` in the `neotales/blood` workspace:

```blood
Package { name: "neotales.x509" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/x509`.
It depends on `neotales.asn1` and `neotales.crypto`.

Key generation and signing operations need `{ std.sys.Random }`;
most operations fail with `X509Error`. In tests, provide
`std.sys.Random.Fixed` for deterministic keys; on a host, provide
`std.sys.Host`. One exception: RSA key generation
(`PrivateKey.generate_rsa`) draws fresh prime candidates repeatedly,
so it needs a counter-advancing source — `std.sys.Host` in production,
or a counter-based test layer such as `SeqRandom` in
`lib/crypto/src/rsa_mldsa_tests.blood`. Under the repeating
`std.sys.Random.Fixed` it fails with `X509Error.RandomError` (bad RSA
sizes still fail with `X509Error.InvalidKey`).

## Examples

**Generate a key, sign, and verify — classical algorithms.**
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
A wrong passphrase fails with `X509Error`. Both directions bound the
PBKDF2 count to `ENCRYPTED_PKCS8_MIN_ITERATIONS`..=`ENCRYPTED_PKCS8_MAX_ITERATIONS`
(2,048..=1,000,000) and passphrases to `MAX_PASSWORD_BYTES` (4,096),
so an untrusted file cannot demand unbounded derivation work:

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
AES-256-CBC) safes and an HMAC-SHA256 MacData under the passphrase,
with `PKCS12_ITERATIONS` = 100,000 iterations by default; choose
another count with `.iterations(n)` (`PKCS12_MIN_ITERATIONS` =
2,048 through `PKCS12_MAX_ITERATIONS` = 1,000,000).

**P-521, RSA, and ML-DSA keys** (all usable as CA keys, leaf keys, CSR
keys, CRL issuers, or PKCS#12 keys; RSA generation accepts 2048, 3072,
or 4096 bits and stores the canonical PKCS#1 encoding, ML-DSA keys are
stored as their RFC 9881 32-byte seed — or, for seedless expanded-key
imports, in expanded form with marker `1`):

```blood
test "p521 rsa and mldsa" {
    provide { std.sys.Random.Fixed } {
        // ECDSA P-521 (OID 1.3.132.0.35, ECDSA-with-SHA-512).
        let p521 = PrivateKey.generate_p521()?
        assert p521.algorithm() == KeyAlgorithm.EcdsaP521
        assert p521.public_key().verify(b"hello", p521.sign(b"hello")?)
        let p521_back = PrivateKey.from_pkcs8_der(p521.to_pkcs8_der()?)?
        assert p521_back.public_key().same_key(p521.public_key())
        assert p521.public_key().to_openssh("login").starts_with("ecdsa-sha2-nistp521 ")

    }
    // RSA generation needs non-repeating entropy (see the note above):
    // a counter-advancing test layer or std.sys.Host, not Random.Fixed.
    // (`SeqRandom` here is the layer from lib/crypto's tests.)
    provide { SeqRandom(move std.sync.Atomic.new(7u64)) } {
        // RSA PKCS#1 v1.5 (SHA-256): PKCS#1 and PKCS#8 both round-trip.
        let rsa = PrivateKey.generate_rsa(2048u64)?
        assert rsa.algorithm() == KeyAlgorithm.Rsa
        assert rsa.public_key().verify(b"hello", rsa.sign(b"hello")?)
        let rsa_pkcs1 = PrivateKey.from_pkcs1_pem(rsa.to_pkcs1_pem()?)?
        assert rsa_pkcs1.public_key().same_key(rsa.public_key())
        let rsa_pkcs8 = PrivateKey.from_pkcs8_der(rsa.to_pkcs8_der()?)?
        assert rsa_pkcs8.public_key().same_key(rsa.public_key())
        assert rsa.public_key().to_openssh("login").starts_with("ssh-rsa ")

        // ML-DSA-65 root signing an ML-DSA-44 TLS leaf.
        let validity = Validity.new(
            UtcTime.new(2026, 1, 1, 0, 0, 0)?,
            UtcTime.new(2030, 1, 1, 0, 0, 0)?,
        )?
        let pq_ca = PrivateKey.generate_mldsa65()?
        assert pq_ca.algorithm() == KeyAlgorithm.MlDsa65
        let pq_root = CertificateBuilder.root_ca(
            DistinguishedName.new().common_name("PQ Root"),
            validity,
        ).self_sign(pq_ca)?
        pq_root.verify_signature_with(pq_ca.public_key())?
        let pq_issuer = Issuer.new(pq_root.clone(), pq_ca)?
        let pq_leaf_key = PrivateKey.generate_mldsa44()?
        let pq_leaf = pq_issuer.issue(
            CertificateBuilder.tls_server(
                DistinguishedName.new().common_name("pq.example"),
                [SubjectAltName.Dns("pq.example")],
                validity,
            ),
            pq_leaf_key.public_key(),
        )?
        pq_leaf.verify_signature_with(pq_issuer.public_key())?
        // RFC 9881 seed-form PKCS#8 (also ML-DSA-87 via generate_mldsa87()).
        let pq_back = PrivateKey.from_pkcs8_pem(pq_leaf_key.to_pkcs8_pem()?)?
        assert pq_back.public_key().same_key(pq_leaf_key.public_key())
    }
}
```

**OpenSSH private keys (`openssh-key-v1`).** Export plain or encrypted
(bcrypt PBKDF, 16 rounds, `aes256-ctr`); import verifies the check
integers and the embedded public key, so a wrong passphrase fails
cleanly. Ed25519, P-256, P-384, P-521, RSA, and ML-DSA-44/65/87 are
supported both ways:

```blood
test "openssh private keys" {
    provide { std.sys.Random.Fixed } {
        let key = PrivateKey.generate_p256()?
        let plain = key.to_openssh_pem("laptop", .None)?
        assert plain.starts_with("-----BEGIN OPENSSH PRIVATE KEY-----")
        let back = PrivateKey.from_openssh_pem(plain, .None)?
        assert back.public_key().same_key(key.public_key())

        let encrypted = key.to_openssh_pem("laptop", .Some("correct horse"))?
        let back2 = PrivateKey.from_openssh_pem(encrypted, .Some("correct horse"))?
        assert back2.public_key().same_key(key.public_key())
        let wrong = try PrivateKey.from_openssh_pem(encrypted, .Some("wrong"))
        assert wrong.is_err()
    }
}
```

For ML-DSA the OpenSSH private section carries the public key and
`seed || public-key` (the same shape as Ed25519's `seed || public`),
which is the section layout this package reads and writes.

**OpenSSH certificates.** `SshCertBuilder` certifies a subject public
key under any supported CA key; options and extensions are encoded in
strict name order. `SshCertificate.from_openssh` parses without
trusting; `verify_signature_with` pins the embedded CA key to the
expected public key and checks the signature:

```blood
test "openssh certificates" {
    provide { std.sys.Random.Fixed } {
        let ca_key = PrivateKey.generate_ed25519()?
        let subject_key = PrivateKey.generate_p256()?
        let cert = SshCertBuilder.new(subject_key.public_key())
            .serial(7u64)
            .key_id("login-7")
            .valid_principals(["alice", "ops"])
            .valid_after(1700000000u64)
            .valid_before(1800000000u64)
            .extensions([SshCertificateOption.new("permit-pty", [])])
            .sign(ca_key)?
        assert cert.cert_type() == SshCertType.User
        assert cert.principals() == ["alice", "ops"]
        cert.verify_signature_with(ca_key.public_key())?

        let line = cert.to_openssh("alice@laptop")
        assert line.starts_with("ecdsa-sha2-nistp256-cert-v01@openssh.com ")
        let reparsed = SshCertificate.from_openssh(line)?
        reparsed.verify_signature_with(ca_key.public_key())?
    }
}
```


## API overview

- **Keys** (`keys.blood`): `PrivateKey.generate_ed25519()` /
  `generate_p256()` / `generate_p384()` / `generate_p521()` /
  `generate_rsa(bits)` (2048/3072/4096) /
  `generate_mldsa44()` / `generate_mldsa65()` / `generate_mldsa87()` /
  `generate(alg)` (each `needs { std.sys.Random }`,
  `fails { X509Error }`; `generate(KeyAlgorithm.Rsa)` uses 2048 bits);
  `algorithm()`, `public_key()`, `sign(msg)`, `wipe()` (volatile-zeroes
  and truncates the secret so the key is unusable afterwards, and
  implements `std.crypto.Wipe`; copyable keys: wiping one copy does not
  wipe earlier clones — `PublicKey.same_key` is `false` for
  empty-bits fallback keys);
  PKCS#8 DER/PEM (`from_pkcs8_der`, `to_pkcs8_pem`, …; RFC 9881 seed
  form for ML-DSA, PKCS#1-in-OCTET-STRING for RSA) and
  encrypted PKCS#8 (`to_encrypted_pkcs8_der` / `_pem`,
  `*_with_iterations`, `from_encrypted_pkcs8_der` / `_pem`,
  `ENCRYPTED_PKCS8_ITERATIONS`); RSA PKCS#1 DER/PEM
  (`to_pkcs1_der` / `_pem`, `from_pkcs1_der` / `_pem`, CRT-validated);
  SEC1 `ECPrivateKey` DER/PEM (`from_sec1_der` / `_pem` for P-256/384/521
  with an explicit `[0]` curve OID — a missing OID is
  `UnsupportedAlgorithm`, a mismatched embedded `[1]` public key is
  `InvalidKey` — and `to_sec1_der` / `_pem`).
  `PublicKey`: `verify(msg, sig) -> bool` (the key's default scheme),
  SPKI DER/PEM round-trips, `same_key(other)`, `key_id_sha256()`.
  `KeyAlgorithm`: `Ed25519`, `EcdsaP256`, `EcdsaP384`, `EcdsaP521`,
  `Rsa`, `MlDsa44`, `MlDsa65`, `MlDsa87`.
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
  `with_extended_key_usage(ekus)`, `.code_signing()` (adds the
  code-signing EKU `1.3.6.1.5.5.7.3.3` and the `digitalSignature` key
  usage), `.authority_info_access(ocsp_urls, ca_issuers_urls)` (AIA
  `1.3.6.1.5.5.7.1.1`), `.crl_distribution_points(urls)` (CDP
  `2.5.29.31`), .extra_extension(oid, critical, value_der)` (adds or
  replaces a custom v3 extension; the OID arcs are `u64`s — arcs above
  `u32.MAX` are rejected at build time — and `value_der` must be one
  DER value — validated at build time, as are retrieval URIs and
  clashes with standard extensions. All builder-managed OIDs
  (BasicConstraints, KeyUsage, EKU, SAN, SKI, AKI, AIA, CDP,
  NameConstraints, CertificatePolicies) are reserved unconditionally),
  and
  `.self_sign(key)` on a builder. `Issuer.new(cert, key)`, `Issuer.public_key()`,
  `Issuer.certificate()`, `Issuer.issue(profile, subject_key)`,
  `Issuer.issue_request(csr, approved)`. `Certificate` inspection:
  `version()`, `serial()` / `serial_number()`, `subject()`,
  `issuer()`, `validity()`, `public_key()`, `sans()`, `is_ca()`,
  `path_len()`, `basic_constraints()`, `key_usage()`,
  `extended_key_usage()`, `subject_key_identifier()`,
  `authority_key_identifier()`, `ocsp_urls()`, `ca_issuers_urls()`,
  `crl_distribution_points()`, `extension_value(oid)` /
  `extension_critical(oid)` for arbitrary extensions, DER/PEM round-trips.
  `CertificateChain.new(certs)`, `from_pem`, `to_pem`, `certs()`, and
  `CertificateChain.from_unordered(certs)` (reorders an arbitrary bag
  leaf-to-root by issuer/subject linkage; structural only — signatures
  are not verified, unlinked certificates keep their relative order).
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
  with `chain(certs)`, `friendly_name(name)`, `iterations(n)` /
  `with_iterations(n)`, `build(passphrase)` → PFX DER (size-capped at
  `MAX_PFX_BYTES`, at most `MAX_BAGS` bags); `PKCS12_ITERATIONS`
  (100,000), `PKCS12_MIN_ITERATIONS` (2,048), `PKCS12_MAX_ITERATIONS`
  (1,000,000).
- **OpenSSH public keys** (`ssh.blood`): `PublicKey.to_openssh(comment)`
  → `ssh-ed25519` / `ecdsa-sha2-nistp256` / `ecdsa-sha2-nistp384` /
  `ecdsa-sha2-nistp521` / `ssh-rsa` / `ssh-mldsa-44` / `ssh-mldsa-65` /
  `ssh-mldsa-87` authorized-keys lines; `PublicKey.from_openssh(line)`
  parses them back; `cert_der_to_authorized_key(der, comment)`
  extracts the subject key from a certificate.
- **OpenSSH private keys** (`ssh_keypair.blood`):
  `PrivateKey.to_openssh_pem(comment, passphrase)` →
  `OPENSSH PRIVATE KEY` (`.None` = unencrypted `openssh-key-v1`,
  `.Some(pw)` = `aes256-ctr` + `bcrypt` KDF, 16 rounds; note
  `aes256-ctr` is unauthenticated legacy OpenSSH encryption — a wrong
  passphrase is detected via the check integers, not a MAC);
  `PrivateKey.from_openssh_pem(pem, passphrase)` imports Ed25519,
  P-256, P-384, P-521, RSA, and ML-DSA-44/65/87 keys and rejects a
  wrong or missing passphrase.
- **OpenSSH certificates** (`ssh_cert.blood`): `SshCertType`
  (`User` / `Host`); `SshCertBuilder.new(subject_key)` (also
  `.user(key)` / `.host(key)`) with `serial`, `key_id`,
  `valid_principals`, `valid_after`, `valid_before`,
  `critical_options`, `extensions`, `cert_type`, `with_nonce`, and
  `.sign(ca_key)` for any supported CA algorithm;
  `SshCertificateOption.new(name, data)`;
  `SshCertificate.from_openssh(line)`, `to_openssh(comment)`,
  `verify_signature_with(ca_pub)`, and getters `algorithm()`,
  `subject_key()` / `public_key()`, `cert_type()`, `serial()`,
  `key_id()`, `principals()`, `valid_after()`, `valid_before()`,
  `nonce()`, `critical_options()`, `extensions()`,
  `signature_key_blob()`, `to_wire()`. Subject algorithms:
  Ed25519, P-256, P-384, P-521, RSA, ML-DSA-44/65/87.

`verify_signature_with` checks one signature only — it is not
RFC 5280 path validation, trust-anchor checking, hostname
matching, or revocation checking.

`X509Error`: `Asn1(neotales.asn1.Asn1Error)`, `Crypto`, `InvalidKey`,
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
