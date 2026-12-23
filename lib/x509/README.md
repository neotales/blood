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
> packages — has not been security audited. Do not use it in production.

## Example

```blood
namespace app

test "hierarchy" {
    provide { std.sys.Random.Fixed } {
        let validity = Validity.new(
            UtcTime { year: 2026, month: 1, day: 1, hour: 0, minute: 0, second: 0 },
            UtcTime { year: 2030, month: 1, day: 1, hour: 0, minute: 0, second: 0 },
        )?
        let root_key = PrivateKey.generate_ed25519()?
        let root = CertificateBuilder.root_ca(
            DistinguishedName.new().common_name("Example Root"),
            validity,
        ).self_sign(root_key)?
        let root_issuer = Issuer.new(root.clone(), move root_key)?

        let leaf_key = PrivateKey.generate_p256()?
        let leaf = root_issuer.issue(
            CertificateBuilder.tls_server(
                DistinguishedName.new().common_name("service.example"),
                [SubjectAltName.Dns("service.example")],
                validity,
            ),
            leaf_key.public_key(),
        )?
        // One signature, not path validation.
        leaf.verify_signature_with(root_issuer.public_key())?
    }
}
```

## Keys

- `PrivateKey.generate_ed25519()`, `generate_p256()`, `generate_p384()`
  (each `needs { std.sys.Random }`)
- PKCS#8 DER/PEM import and export (`from_pkcs8_der`, `to_pkcs8_pem`, …)
- Encrypted PKCS#8 (RFC 5958 `EncryptedPrivateKeyInfo`, PEM label
  `ENCRYPTED PRIVATE KEY`): `to_encrypted_pkcs8_der` /
  `to_encrypted_pkcs8_pem` export with PBES2 (PBKDF2-HMAC-SHA256 +
  AES-256-CBC, `ENCRYPTED_PKCS8_ITERATIONS` iterations by default; use
  the `*_with_iterations` variants to choose the count);
  `from_encrypted_pkcs8_der` / `from_encrypted_pkcs8_pem` import PBES2
  with PBKDF2-HMAC-SHA-256 or HMAC-SHA-512 and AES-256-CBC or
  AES-128-CBC, so keys produced by OpenSSL (`openssl pkcs8 -topk8`)
  load. A wrong passphrase fails with `X509Error`.
- `sign(msg)` returns raw Ed25519 signatures and DER `Ecdsa-Sig-Value`
  signatures for ECDSA; `PublicKey.verify(msg, sig)` checks them.
- SPKI DER/PEM import and export (`from_spki_der`, `to_spki_pem`, …)

## Certificates, CSRs, and CRLs

- `CertificateBuilder.root_ca`, `intermediate_ca`, `tls_server`,
  `tls_client`, with `with_serial` and `add_san`
- `Issuer.new` (checks the key matches a CA certificate with
  `keyCertSign`), `Issuer.issue`, and `Issuer.issue_request` (verifies the
  CSR proof of possession first; only the approved profile is copied)
- `Certificate` inspection: `version`, `serial`, `subject`, `issuer`,
  `validity`, `public_key`, `sans`, `is_ca`, `path_len`,
  `verify_signature_with`, and PEM/DER round-trips; `CertificateChain` PEM
  bundles
- `RequestBuilder` / `CertificateRequest` (PKCS#10) with
  `verify_signature()`
- `CrlBuilder` / `CertificateRevocationList` (X.509 v2, `sign(issuer)`)
  with `verify_signature_with`

`verify_signature_with` checks one signature only — it is not RFC 5280
path validation, trust-anchor checking, hostname matching, or revocation
checking.

## PKCS#12 and OpenSSH

- `Pkcs12Builder` exports a PFX with PBES2 (PBKDF2-HMAC-SHA256 +
  AES-256-CBC) safes and an HMAC-SHA256 MacData (RFC 7292 Appendix B KDF),
  under a passphrase; the key must match the leaf certificate.
- `PublicKey.to_openssh(comment)` renders `ssh-ed25519`,
  `ecdsa-sha2-nistp256`, or `ecdsa-sha2-nistp384` authorized-keys lines;
  `cert_der_to_authorized_key(der, comment)` extracts the subject key
  from a certificate.

## Tests

```sh
blood test lib/x509
blood check
blood lint
```
