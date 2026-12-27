# neotales.auth

Provides tenant-scoped sign-in, sessions, MFA, authorization, and offline JWT verification.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/auth --name neotales.auth
```

The package declares `caps: [.Random, .Clock]`.

## What you can do

**Register and sign in.** Supply the `AuthStore`, `AuditHook`, random source, and clock at the application root. 🔐

```blood
let engine = neotales.auth.AuthEngine.new(digest_key, mfa_key, "mfa-key-2026-01")
let tenant = engine.create_tenant("Acme", 1_700_000_000u64)?
let user = engine.register(tenant.id, "ada@example.com", "password", 1_700_000_010u64)?
match engine.sign_in(tenant.id, "ada@example.com", "password", 1_700_000_040u64)? {
    .Session(issued) => {
        let session = engine.resolve_session(issued.token, 1_700_000_050u64)?
    }
    .MfaRequired(challenge) => (),
}
```

**Verify an offline JWT.** The verifier requires an explicit algorithm allowlist and an `exp` claim.

```blood
let verifier = neotales.auth.JwtVerifier.with_algorithms(
    [neotales.auth.VerifierKey { kid: "2026-01", alg: .ES256, material: sec1_uncompressed_65_bytes }],
    [.ES256, .HS256])
let claims = verifier.verify(token, now_unix)?
```

This package and Blood crypto are pre-alpha and unaudited. Do not use them for production secrets.

## Licence

[MIT](../../LICENSE.md)
