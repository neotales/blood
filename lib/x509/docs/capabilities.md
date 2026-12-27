# Capabilities

This page describes what `neotales.x509` implements: X.509 certificates, certificate requests, CRLs, PKCS#12 export, and OpenSSH keys and certificates, plus RFC 5280 path validation. Blood crypto and TLS packages are unaudited. Do not use this package in production.

## Keys

`PrivateKey` and `PublicKey` support six algorithms (`KeyAlgorithm`):

| Algorithm | Variants | Generation | Notes |
| --- | --- | --- | --- |
| Ed25519 | `.Ed25519` | `PrivateKey.generate_ed25519()`, `PrivateKey.generate(.Ed25519)` | RFC 8410. |
| ECDSA P-256 | `.EcdsaP256` | `generate_p256()` | SHA-256. |
| ECDSA P-384 | `.EcdsaP384` | `generate_p384()` | SHA-384. |
| ECDSA P-521 | `.EcdsaP521` | `generate_p521()` | SHA-512. |
| RSA | `.Rsa` | `generate_rsa(bits)` | PKCS#1 v1.5 signatures. RSA signing requires at least 2048 bits (`MIN_RSA_SIGN_BITS`). |
| ML-DSA-44, ML-DSA-65, ML-DSA-87 | `.MlDsa44`, `.MlDsa65`, `.MlDsa87` | `generate_mldsa44()`, `generate_mldsa65()`, `generate_mldsa87()` | RFC 9881. |

All `generate*` functions need `std.sys.Random`. Keys sign and verify raw messages with `PrivateKey.sign(msg)` and `PublicKey.verify(msg, sig)`. `PrivateKey.wipe()` zeroes key material; `PublicKey.same_key` compares keys and `PublicKey.key_id_sha256` returns a key identifier.

Private key encodings:

| Format | API |
| --- | --- |
| PKCS#8 (DER and PEM) | `from_pkcs8_der`, `from_pkcs8_pem`, `to_pkcs8_der`, `to_pkcs8_pem` |
| PKCS#1 (DER and PEM, RSA) | `from_pkcs1_der`, `from_pkcs1_pem`, `to_pkcs1_der`, `to_pkcs1_pem` |
| SEC1 (DER and PEM, EC) | `from_sec1_der`, `from_sec1_pem`, `to_sec1_der`, `to_sec1_pem` |
| Encrypted PKCS#8 (DER and PEM) | `from_encrypted_pkcs8_der(der, passphrase)`, `from_encrypted_pkcs8_pem(pem, passphrase)`, `to_encrypted_pkcs8_der(k, passphrase)`, `to_encrypted_pkcs8_der_with_iterations`, `to_encrypted_pkcs8_pem`, `to_encrypted_pkcs8_pem_with_iterations` |

Encrypted PKCS#8 iteration counts are bounded by `ENCRYPTED_PKCS8_MIN_ITERATIONS` and `ENCRYPTED_PKCS8_MAX_ITERATIONS`; `ENCRYPTED_PKCS8_ITERATIONS` is the default used by the non-parameterized writers.

Public key encodings: `PublicKey.from_spki_der`, `from_spki_pem`, `to_spki_der`, `to_spki_pem`.

## Certificates

`Certificate` parses DER and PEM (`from_der`, `from_pem`) and writes them back (`to_der`, `to_pem`). Accessors: `subject`, `issuer`, `subject_der`, `issuer_der`, `serial` / `serial_number`, `validity`, `version`, `public_key`, `is_ca`, `path_len`, `basic_constraints`, `key_usage`, `extended_key_usage`, `sans`, `subject_key_identifier`, `authority_key_identifier`, `ocsp_urls`, `ca_issuers_urls`, `crl_distribution_points`, `extension_value(oid)`, `extension_critical(oid)`, and `verify_signature_with(issuer_key)` for a single signature check. Signature checks alone do not perform path validation; use `verify_chain` (below) for that.

Names are `DistinguishedName` values built with `DistinguishedName.new()` and chained builders: `common_name`, `organization`, `organizational_unit`, `country`, `state` / `state_or_province`, `locality`, and generic `attribute(oid, value)`. Read back with `common_name_value`, `organization_value`, `values_for_oid`, `encode_der`, `decode_der`, and `is_empty`. Times are `UtcTime { year, month, day, hour, minute, second }` built with `UtcTime.new(...)` and windowed with `Validity.new(not_before, not_after)`; `Validity.contains(t)` tests a point in time.

Subject alternative names (`SubjectAltName`) cover DNS names, IPv4 and IPv6 addresses, email addresses, and URIs: `.Dns(str)`, `.Ip4([u8; 4])`, `.Ip6([u8; 16])`, `.Email(str)`, `.Uri(str)`.

## Building certificates

`CertificateBuilder` profiles issue through two paths:

| Path | API |
| --- | --- |
| Self-signed | `CertificateBuilder.self_sign(profile, key)` needs `std.sys.Random` |
| Issued by a CA | `Issuer.new(cert, key)`, then `issuer.issue(profile, subject_public_key)` needs `std.sys.Random`; `issuer.issue_request(csr, approved_profile)` for CSRs |

Profile constructors: `CertificateBuilder.new(subject, validity)`, `.root_ca(subject, validity)`, `.intermediate_ca(subject, validity, path_len)`, `.tls_server(subject, sans, validity)`, `.tls_client(subject, sans, validity)`, `.code_signing()`, and `.from_request(csr, validity)`. Refine a profile with `add_san`, `with_key_usage`, `with_extended_key_usage`, `with_serial`, `extra_extension(oid, critical, value_der)`, `crl_distribution_points(urls)`, and `authority_info_access(ocsp_urls, ca_issuers_urls)`.

`KeyUsage` is a bit set built with `KeyUsage.new()` plus `contains` / `is_empty` checks. `ExtendedKeyUsage` values include `ServerAuth`, `ClientAuth`, `CodeSigning`, `EmailProtection`, `TimeStamping`, `OcspSigning`, and `Any`. `BasicConstraints.ca(path_len)` and `BasicConstraints.leaf()` describe CA status.

`Issuer.new(cert, key)` validates that the certificate can act as an issuer. `Issuer.wipe()` zeroes the signing key in place; issuing through a wiped issuer fails, while the certificate half remains readable through `issuer.certificate()`. `Issuer.public_key()` returns the issuer public key.

`CertificateChain` bundles ordered certificates: `new(certs)`, `from_unordered(certs)`, `from_pem(pem)`, `certs()`, `to_pem()`. Chain sizes are capped (`MAX_CHAIN_CERTIFICATES`, `MAX_CHAIN_PEM_BYTES`).

## Certificate requests

`RequestBuilder.new(subject)` builds a CSR: `add_san`, `san(sans)`, `with_key_usage`, `with_extended_key_usage`, then `sign(key)`. The result is a `CertificateRequest` with `from_der`, `from_pem`, `to_der`, `to_pem`, `subject`, `subject_der`, `public_key()`, `sans`, `key_usage`, `extended_key_usage`, `extension_value`, `extension_critical`, and `verify_signature` (checks the self-signature).

To mint a certificate from a CSR, start from `CertificateBuilder.from_request(csr, validity)`, which carries subject, SANs, key usage, and extended key usage into the profile, then issue with `issuer.issue_request(csr, profile)` or self-sign the profile.

## Path validation (RFC 5280)

`Certificate.verify_chain(cert, opts)` builds a chain from the leaf through intermediates to a trusted root and returns the validated `CertificateChain`. It checks signatures, validity at `now_unix_secs`, basic constraints and path length, key usage, extended key usage, unknown critical extensions, and name matching.

Build options with `VerifyOptions`:

| Builder | Effect |
| --- | --- |
| `VerifyOptions.new(roots)` | Trust pool (`CertPool`) of roots. |
| `.roots(pool)` / `.with_intermediates(pool)` / `.intermediates(pool)` | Set roots or intermediates. |
| `.now_unix_secs(secs)` | Validation time. There is no implicit wall clock: always set this. |
| `.dns_name(name)` | Require a DNS SAN match. Wildcards (`*.example.com`) match a single label only; matching is case-insensitive. |
| `.ip_addr(bytes)` | Require an IP SAN match (4-byte IPv4 or 16-byte IPv6). |
| `.email(mail)` | Require an email SAN match (case-insensitive). |
| `.required_eku(eku)` | Require the extended key usage on the leaf, and on intermediates when present. |
| `.max_chain_depth(n)` | Cap the chain depth. |

`CertPool` is a set of trusted certificates: `CertPool.new()`, `CertPool.from_certs(certs)`, `CertPool.from_pem(pem)`, `add(cert)`, `certs()`, `len()`, `is_empty()`.

Validation rules worth knowing:

- A leaf that is itself in the roots pool validates directly.
- Intermediates that issue certificates must be CA certificates with correct path length and `keyCertSign` usage. A leaf certificate presented as an intermediate is rejected.
- Unknown critical extensions on the leaf cause rejection. Known extensions (basic constraints, key usage, extended key usage, SAN, subject and authority key identifiers, CRL distribution points, authority information access, certificate policies) are understood.
- A trust anchor copied by subject and public key but signed by someone else is rejected: the chain must reach a root whose own signature verifies with its own key.
- `now_unix_secs` boundary instants (exactly `notBefore`, exactly `notAfter`) are treated per the test suite: mid-window times pass; times outside the window fail.

Single-signature checks (`verify_signature_with`) remain available for pinned-key verification, but they do not build chains, check expiry, or enforce CA rules.

## CRLs

`CertificateRevocationList` parses DER and PEM (`from_der`, `from_pem`) and writes them back (`to_der`, `to_pem`). Checks:

| Check | Behaviour |
| --- | --- |
| `is_revoked(crl, serial)` | True when the serial is listed. Leading zero bytes on the presented serial are tolerated; an empty serial is never revoked. |
| `is_valid_at(crl, now_unix_secs)` | True from `this_update` up to (but not including) `next_update`. |
| `this_update()`, `next_update()`, `issuer()`, `revoked_certificates()`, `verify_signature_with(issuer_key)` | Metadata and signature check. |

Build CRLs with `CrlBuilder.new(this_update)`, then `.next_update(t)`, `.revoke(serial, date)` (or `.add_revoked(entry)`), then `.sign(issuer)` or `issuer.issue_crl(builder)`. Revoked entries are capped (`MAX_REVOKED_ENTRIES`).

## PKCS#12 export

`Pkcs12Builder.new(cert, key)` bundles a certificate and private key into a PKCS#12 (PFX) blob: `.chain(certs)` adds chain certificates, `.friendly_name(name)` sets the friendly name, `.iterations(n)` / `.with_iterations(n)` set the protecting iteration count (bounded by `PKCS12_MIN_ITERATIONS` and `PKCS12_MAX_ITERATIONS`; default `PKCS12_ITERATIONS`), then `.build(passphrase)` needs `std.sys.Random` and returns the PFX bytes. `Pkcs12Builder.wipe()` zeroes the key material; building through a wiped builder fails. Output size is capped at `MAX_PFX_BYTES`.

## OpenSSH keys and certificates

OpenSSH text formats:

| Operation | API |
| --- | --- |
| Public key line out | `PublicKey.to_openssh(pk, comment)` |
| Public key line in | `PublicKey.from_openssh(line)` |
| Private key out (plain or passphrase-encrypted) | `PrivateKey.to_openssh_pem(k, comment, passphrase)` where `passphrase` is `Option<str>`; needs `std.sys.Random` |
| Private key out (AES-256-GCM) | `PrivateKey.to_openssh_pem_aes256_gcm(k, comment, passphrase)` writes `aes256-gcm@openssh.com` keys; needs `std.sys.Random` |
| Private key in | `PrivateKey.from_openssh_pem(pem, passphrase)` with `Option<str>`; accepts plain, `aes256-ctr` / `aes256-cbc` (bcrypt), and `aes256-gcm@openssh.com` keys. Wrong or missing passphrases fail. |
| X.509 cert to authorized_keys | `cert_der_to_authorized_key(der, comment)` |

Supported OpenSSH key types include Ed25519, ECDSA P-256, P-384, and P-521, RSA, and ML-DSA (44, 65, 87). Encrypted exports reject empty or oversized passphrases.

OpenSSH certificates (`SshCertificate`) are built with `SshCertBuilder`:

- Constructors: `SshCertBuilder.new(subject_key)`, `.user(subject_key)`, `.host(subject_key)`.
- Setters: `.serial(n)`, `.key_id(id)`, `.valid_principals(list)` / `.principals(list)`, `.valid_after(secs)` / `.valid_before(secs)`, `.cert_type(SshCertType)` / `.certificate_type(...)`, `.critical_options(list)` / `.add_critical_option(option)`, `.extensions(list)` / `.add_extension(option)`, `.with_nonce(bytes)`, `.subject_key(key)`.
- Sign with `.sign(ca_key)` (needs `std.sys.Random`).

Read back with `SshCertificate.from_openssh(line)`, `to_openssh(cert, comment)`, `to_wire()`, `algorithm()`, `cert_type()`, `serial()`, `key_id()`, `nonce()`, `principals()` / `valid_principals()`, `critical_options()`, `extensions()`, `valid_after()`, `valid_before()`, `public_key()` / `subject_key()`, `signature_key_blob()`, `verify_signature_with(cert, ca_pub)`, and `verify(cert, ca_pub, expected_type, principal, now_unix_secs)` for full checks (type, principal, and validity window). Options are `SshCertificateOption.new(name, data)` with `name()` / `data()` accessors. Principals and options are capped (`MAX_SSH_PRINCIPALS`, `MAX_SSH_OPTIONS`).

## OID constants

The `oid.blood` module exports the X.509 and PKCS OIDs used by this package as `[u32; N]` constants, including `OID_CN`, `OID_C`, `OID_L`, `OID_ST`, `OID_O`, `OID_OU`, `OID_SERVER_AUTH`, `OID_CLIENT_AUTH`, `OID_CODE_SIGNING`, `OID_EMAIL_PROTECTION`, `OID_TIME_STAMPING`, `OID_OCSP_SIGNING`, `OID_BASIC_CONSTRAINTS`, `OID_KEY_USAGE`, `OID_EXT_KEY_USAGE`, `OID_SUBJECT_ALT_NAME`, `OID_ED25519`, `OID_RSA_ENCRYPTION`, `OID_EC_PUBLIC_KEY`, `OID_PRIME256V1`, `OID_SECP384R1`, `OID_SECP521R1`, and the ML-DSA OIDs `OID_ML_DSA_44`, `OID_ML_DSA_65`, `OID_ML_DSA_87`. Error taxonomy is `X509Error` with `MAX_DOCUMENT_BYTES` and related caps in the root module.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Ed25519, ECDSA P-256/P-384/P-521, RSA (2048+ bits for signing), and ML-DSA keys | RSA signing below 2048 bits |
| PKCS#8, PKCS#1, SEC1 private keys, encrypted PKCS#8 | Other private key containers |
| Self-signed and CA-issued certificates, intermediates with path length | |
| CSRs: build, sign, parse, verify self-signature, issue from request | CSR attributes beyond SAN, key usage, and extended key usage |
| RFC 5280 path validation with DNS, IP, email, and EKU requirements | Name constraints processing, policy processing beyond recognition of the criticality rules above, OCSP fetching |
| CRL build and parse, revocation and freshness checks | Delta CRLs and indirect CRLs |
| PKCS#12 export with chain certificates | PKCS#12 import API in this package |
| OpenSSH plain and encrypted (`aes256-gcm@openssh.com`, bcrypt-protected `aes256-ctr`/`cbc`) keys | |
| OpenSSH user and host certificates: build, parse, verify | |
| DER and PEM for certificates, CSRs, CRLs, and keys | |
