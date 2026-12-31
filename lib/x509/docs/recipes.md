# Recipes

Pasteable Blood 0.0.29 snippets for `neotales.x509`. Blood crypto and TLS packages are unaudited; do not use this package in production. Key generation and issuance need `std.sys.Random`; the snippets use `std.sys.Random.Fixed` inside `test` blocks for determinism, and applications should provide `std.sys.Random.Live` instead. Validity windows below use 2026-01-01 to 2030-01-01 and the Unix instant 1800000000 (2027-01-15) as "now".

## Generate a key and sign a message

```blood
test "key sign verify" {
    provide { std.sys.Random.Fixed } {
        let key = neotales.x509.PrivateKey.generate_ed25519()?
        let signature = key.sign(b"message")?
        assert key.public_key().verify(b"message", signature)
    }
}
```

Other generators: `generate_p256`, `generate_p384`, `generate_p521`, `generate_rsa(bits)` (2048, 3072, or 4096-oriented sizes; signing requires at least 2048 bits), `generate_mldsa44`, `generate_mldsa65`, `generate_mldsa87`, and `PrivateKey.generate(KeyAlgorithm)`.

## Build a root CA and issue a leaf

```blood
test "root and leaf" {
    provide { std.sys.Random.Fixed } {
        let validity = neotales.x509.Validity.new(
            neotales.x509.UtcTime { year: 2026, month: 1, day: 1, hour: 0, minute: 0, second: 0 },
            neotales.x509.UtcTime { year: 2030, month: 1, day: 1, hour: 0, minute: 0, second: 0 })?
        let root_key = neotales.x509.PrivateKey.generate_ed25519()?
        let root = neotales.x509.CertificateBuilder.root_ca(
            neotales.x509.DistinguishedName.new().common_name("Example Root"), validity)
            .self_sign(root_key.clone())?
        assert root.is_ca()
        let issuer = neotales.x509.Issuer.new(root.clone(), root_key)?
        let leaf_key = neotales.x509.PrivateKey.generate_p256()?
        let leaf = issuer.issue(
            neotales.x509.CertificateBuilder.tls_server(
                neotales.x509.DistinguishedName.new().common_name("service.example"),
                [neotales.x509.SubjectAltName.Dns("service.example")], validity),
            leaf_key.public_key())?
        assert leaf.verify_signature_with(issuer.public_key()).is_ok()
    }
}
```

`self_sign` consumes the profile and the key by value in the builder chain; `Issuer.new` takes ownership of the CA certificate and key. `issuer.issue` signs the profile for the subject public key. PEM forms: `leaf.to_pem()`, `neotales.x509.Certificate.from_pem(pem_text)?`, `leaf.to_der()` / `Certificate.from_der(der)?`.

## Verify a chain with `verify_chain`

Signature checks alone do not validate a path. Build pools and options, set the validation time explicitly, and call `verify_chain`:

```blood
test "chain verification" {
    provide { std.sys.Random.Fixed } {
        let validity = neotales.x509.Validity.new(
            neotales.x509.UtcTime { year: 2026, month: 1, day: 1, hour: 0, minute: 0, second: 0 },
            neotales.x509.UtcTime { year: 2030, month: 1, day: 1, hour: 0, minute: 0, second: 0 })?
        let root_key = neotales.x509.PrivateKey.generate_ed25519()?
        let root = neotales.x509.CertificateBuilder.root_ca(
            neotales.x509.DistinguishedName.new().common_name("Verify Root"), validity)
            .self_sign(root_key.clone())?
        let issuer = neotales.x509.Issuer.new(root.clone(), root_key)?
        let leaf_key = neotales.x509.PrivateKey.generate_p256()?
        let leaf = issuer.issue(
            neotales.x509.CertificateBuilder.tls_server(
                neotales.x509.DistinguishedName.new().common_name("service.example"),
                [neotales.x509.SubjectAltName.Dns("service.example")], validity),
            leaf_key.public_key())?
        let chain = leaf.verify_chain(
            neotales.x509.VerifyOptions.new(neotales.x509.CertPool.from_certs([root.clone()]))
                .now_unix_secs(1800000000u64)
                .dns_name("service.example")
                .required_eku(neotales.x509.ExtendedKeyUsage.ServerAuth))?
        assert chain.certs().len() == 2u64
    }
}
```

Intermediates go in a second pool: `.intermediates(CertPool.from_certs([intermediate]))`. Name requirements: `.dns_name(name)` (wildcards match one label), `.ip_addr([127u8, 0u8, 0u8, 1u8])`, `.email("ops@example.com")`. The returns are a `bool`-free fallible API: `verify_chain` fails with `X509Error` on any rejection (expired, untrusted root, wrong name, path-length violation, unknown critical extension).

## Create a certificate signing request and issue from it

```blood
test "csr flow" {
    provide { std.sys.Random.Fixed } {
        let validity = neotales.x509.Validity.new(
            neotales.x509.UtcTime { year: 2026, month: 1, day: 1, hour: 0, minute: 0, second: 0 },
            neotales.x509.UtcTime { year: 2030, month: 1, day: 1, hour: 0, minute: 0, second: 0 })?
        let csr_key = neotales.x509.PrivateKey.generate_p256()?
        let csr = neotales.x509.RequestBuilder.new(
            neotales.x509.DistinguishedName.new().common_name("req.example"))
            .add_san(neotales.x509.SubjectAltName.Dns("req.example"))
            .sign(csr_key)?
        csr.verify_signature()?
        let root_key = neotales.x509.PrivateKey.generate_ed25519()?
        let root = neotales.x509.CertificateBuilder.root_ca(
            neotales.x509.DistinguishedName.new().common_name("Req Root"), validity)
            .self_sign(root_key.clone())?
        let issuer = neotales.x509.Issuer.new(root.clone(), root_key)?
        let profile = neotales.x509.CertificateBuilder.from_request(csr.clone(), validity)?
        let issued = issuer.issue_request(csr, profile)?
        assert issued.subject()?.common_name_value() == .Some("req.example")
        assert issued.verify_signature_with(issuer.public_key()).is_ok()
    }
}
```

`CertificateBuilder.from_request` carries the CSR subject, SANs, key usage, and extended key usage into the issuance profile, so policy (EKU, SANs) stays with the requester unless the CA rewrites the profile before calling `issue_request`.

## Build a CRL and check revocation

```blood
test "crl" {
    provide { std.sys.Random.Fixed } {
        let start = neotales.x509.UtcTime { year: 2026, month: 1, day: 1, hour: 0, minute: 0, second: 0 }
        let end = neotales.x509.UtcTime { year: 2030, month: 1, day: 1, hour: 0, minute: 0, second: 0 }
        let validity = neotales.x509.Validity.new(start, end)?
        let root_key = neotales.x509.PrivateKey.generate_ed25519()?
        let root = neotales.x509.CertificateBuilder.root_ca(
            neotales.x509.DistinguishedName.new().common_name("CRL Root"), validity)
            .self_sign(root_key.clone())?
        let issuer = neotales.x509.Issuer.new(root.clone(), root_key)?
        let crl = issuer.issue_crl(
            neotales.x509.CrlBuilder.new(start).next_update(end).revoke([0x2Au8], start))?
        assert crl.is_revoked([0x2Au8])
        assert crl.is_revoked([0u8, 0x2Au8])
        assert !crl.is_revoked([0x2Bu8])
        assert crl.is_valid_at(1800000000u64)
        assert !crl.is_valid_at(1893456000u64)
    }
}
```

The builder form is equivalent: `CrlBuilder.new(this_update).next_update(t).revoke(serial, date).sign(issuer)`. `is_valid_at` is true from `this_update` until (not including) `next_update`. Leading zero bytes in the presented serial are tolerated; an empty serial is never revoked. Parse external CRLs with `CertificateRevocationList.from_der` / `from_pem` and check the signature with `crl.verify_signature_with(issuer.public_key())`.

## Export a PKCS#12 bundle

```blood
test "pkcs12 export" {
    provide { std.sys.Random.Fixed } {
        let start = neotales.x509.UtcTime { year: 2026, month: 1, day: 1, hour: 0, minute: 0, second: 0 }
        let end = neotales.x509.UtcTime { year: 2030, month: 1, day: 1, hour: 0, minute: 0, second: 0 }
        let validity = neotales.x509.Validity.new(start, end)?
        let leaf_key = neotales.x509.PrivateKey.generate_p256()?
        let leaf = neotales.x509.CertificateBuilder.tls_server(
            neotales.x509.DistinguishedName.new().common_name("bundle.example"),
            [neotales.x509.SubjectAltName.Dns("bundle.example")], validity)
            .self_sign(leaf_key.clone())?
        let pfx: Vec<u8> = neotales.x509.Pkcs12Builder.new(leaf, leaf_key)?
            .friendly_name("bundle.example")
            .build("change-me-passphrase")?
        assert pfx.len() > 0u64
    }
}
```

Add chain certificates with `.chain(certs)` and tune the protecting iterations with `.iterations(n)` (bounded by `PKCS12_MIN_ITERATIONS` and `PKCS12_MAX_ITERATIONS`). `Pkcs12Builder.wipe()` zeroes the key; building afterwards fails.

## Serialize and parse private keys

```blood
test "key formats" {
    provide { std.sys.Random.Fixed } {
        let key = neotales.x509.PrivateKey.generate_p256()?
        let pkcs8_pem = key.to_pkcs8_pem()?
        let back = neotales.x509.PrivateKey.from_pkcs8_pem(pkcs8_pem)?
        assert back.public_key().same_key(key.public_key())
        let encrypted = key.to_encrypted_pkcs8_pem("correct horse")?
        let opened = neotales.x509.PrivateKey.from_encrypted_pkcs8_pem(encrypted, "correct horse")?
        assert opened.public_key().same_key(key.public_key())
    }
}
```

EC keys also round-trip through SEC1 (`to_sec1_pem`, `from_sec1_pem`) and RSA keys through PKCS#1 (`to_pkcs1_pem`, `from_pkcs1_pem`). DER forms drop the `_pem` suffix.

## OpenSSH public keys and certificates

```blood
test "openssh keys" {
    provide { std.sys.Random.Fixed } {
        let key = neotales.x509.PrivateKey.generate_ed25519()?
        let line = key.public_key().to_openssh("alice@laptop")
        assert neotales.x509.PublicKey.from_openssh(line)?.same_key(key.public_key())
        let pem = key.to_openssh_pem_aes256_gcm("alice@laptop", "correct horse")?
        let back = neotales.x509.PrivateKey.from_openssh_pem(pem, .Some("correct horse"))?
        assert back.public_key().same_key(key.public_key())
    }
}
```

Plain exports use `to_openssh_pem(comment, .None)`; the `aes256-gcm@openssh.com` writer takes the passphrase directly and rejects an empty one. Imports accept plain, bcrypt-protected (`aes256-ctr` / `aes256-cbc`), and GCM keys, and fail on a wrong or missing passphrase.

```blood
test "openssh certificate" {
    provide { std.sys.Random.Fixed } {
        let ca_key = neotales.x509.PrivateKey.generate_ed25519()?
        let subject_key = neotales.x509.PrivateKey.generate_p256()?
        let cert = neotales.x509.SshCertBuilder.user(subject_key.public_key())
            .serial(3u64)
            .key_id("login-3")
            .valid_principals(["alice", "ops"])
            .valid_after(1700000000u64)
            .valid_before(1800000000u64)
            .sign(ca_key)?
        let line = cert.to_openssh("alice@laptop")
        let reparsed = neotales.x509.SshCertificate.from_openssh(line)?
        reparsed.verify(ca_key.public_key(), .Some(.User), .Some("alice"), 1800000000u64)?
    }
}
```

`SshCertBuilder.new(subject_public_key)`, `.user(...)`, and `.host(...)` select the certificate type. `verify(cert, ca_pub, expected_type, principal, now_unix_secs)` checks signature, type, principal, and the validity window together; `verify_signature_with` checks only the signature. Certificate type values are `SshCertType.User` and `SshCertType.Host`.

## Wipe keys when finished

```blood
test "wipe" {
    provide { std.sys.Random.Fixed } {
        let mut key = neotales.x509.PrivateKey.generate_p256()?
        key.wipe()
        assert (try key.sign(b"message")).is_err()
    }
}
```

Signing with a wiped key fails. The same wipe discipline applies to `Issuer` and `Pkcs12Builder` values that hold private keys.
