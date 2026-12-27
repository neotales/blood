# neotales.x509

Creates and inspects X.509 certificates, CSRs, CRLs, and private-key formats.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/x509 --name neotales.x509
```

Blood crypto and TLS packages are unaudited. Do not use this package in production.

## What you can do

**Generate a key and verify a signature.** ✨ Provide a random source for key generation.

```blood
provide { std.sys.Random.Fixed } {
    let key = neotales.x509.PrivateKey.generate_ed25519()?
    let signature = key.sign(b"message")?
    assert key.public_key().verify(b"message", signature)
}
```

**Build a root CA and issue a leaf.** 🏭 `Issuer` signs profiles for subject public keys. Signature checks alone do not perform RFC 5280 path validation; use `Certificate.verify_chain` with `VerifyOptions` and `CertPool` for path building, validity, CA and EKU checks, and DNS, IP, and email SAN matching.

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
        let issuer = neotales.x509.Issuer.new(root.clone(), root_key)?
        let leaf_key = neotales.x509.PrivateKey.generate_p256()?
        let leaf = issuer.issue(
            neotales.x509.CertificateBuilder.tls_server(
                neotales.x509.DistinguishedName.new().common_name("service.example"),
                [neotales.x509.SubjectAltName.Dns("service.example")], validity),
            leaf_key.public_key())?
        leaf.verify_signature_with(issuer.public_key())?
        let chain = leaf.verify_chain(
            neotales.x509.VerifyOptions.new(neotales.x509.CertPool.from_certs([root.clone()]))
                .now_unix_secs(1800000000u64)
                .dns_name("service.example"))?
        assert chain.certs().len() == 2u64
    }
}
```

**Sign a CSR and issue from it.** 📝 `CertificateBuilder.from_request` carries the CSR subject, SANs, key usage, and extended key usage into the profile.

```blood
test "csr flow" {
    provide { std.sys.Random.Fixed } {
        let csr_key = neotales.x509.PrivateKey.generate_p256()?
        let csr = neotales.x509.RequestBuilder.new(
            neotales.x509.DistinguishedName.new().common_name("req.example"))
            .add_san(neotales.x509.SubjectAltName.Dns("req.example"))
            .sign(csr_key)?
        csr.verify_signature()?
    }
}
```

**Revoke with a CRL and bundle with PKCS#12.** 🚫 `CrlBuilder` signs revocation lists whose freshness `is_valid_at` checks. `Pkcs12Builder` exports a certificate and key as one passphrase-protected blob.

```blood
test "crl and pkcs12" {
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
        assert crl.is_revoked([0x2Au8]) && crl.is_valid_at(1800000000u64)
    }
}
```

**Speak OpenSSH.** 🔑 Public keys render as authorized_keys lines, private keys round-trip as OpenSSH PEM including `aes256-gcm@openssh.com` encryption, and `SshCertBuilder` mints user and host certificates.

```blood
test "openssh" {
    provide { std.sys.Random.Fixed } {
        let key = neotales.x509.PrivateKey.generate_ed25519()?
        let line = key.public_key().to_openssh("alice@laptop")
        assert neotales.x509.PublicKey.from_openssh(line)?.same_key(key.public_key())
    }
}
```

**Read the deep-dive docs.** 📚 [Capabilities](docs/capabilities.md) covers path validation rules, CRL checks, PKCS#12, and OpenSSH formats with a supported vs not yet supported table. [Recipes](docs/recipes.md) has pasteable snippets for CA hierarchies, CSR signing, chain verification, CRLs, PKCS#12, and OpenSSH keys and certificates.

## Licence

[MIT](../../LICENSE.md)
