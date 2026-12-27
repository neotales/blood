# neotales.x509

Creates and inspects X.509 certificates, CSRs, CRLs, and private-key formats.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/x509 --name neotales.x509
```

## What you can do

**Generate a key and verify a signature.** Provide a random source for key generation. ✨

```blood
provide { std.sys.Random.Fixed } {
    let key = PrivateKey.generate_ed25519()?
    let signature = key.sign(b"message")?
    assert key.public_key().verify(b"message", signature)
}
```

Blood crypto and TLS packages are unaudited. Do not use this package in production. Signature checks alone do not perform RFC 5280 path validation; use `Certificate.verify_chain` with `VerifyOptions`/`CertPool` for path building, validity, CA/EKU checks, and DNS/IP/email SAN matching.

## Licence

[MIT](../../LICENSE.md)
