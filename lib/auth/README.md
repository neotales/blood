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


**Enrol in MFA and issue API keys.** 🔑 `enroll_mfa` returns a base32 secret shown once; `confirm_mfa` returns 10 recovery codes once. API-key principals carry scopes, never the owner's roles.

```blood
let enrollment = engine.enroll_mfa(user.id, 1_700_000_100u64)?
let secret_bytes = std.enc.base32_decode_vec(
    std.bytes.of_str(enrollment.secret_base32),
    std.enc.Base32.StandardNoPad)?
let codes: Vec<str> = engine.confirm_mfa(user.id, neotales.auth.totp(secret_bytes.clone(), 1_700_000_110u64)?, 1_700_000_110u64)?
let (summary, presented) = engine.create_api_key_for(
    neotales.auth.ApiKeyRequest {
        tenant_id: tenant.id.clone(),
        owner: .User(user.id.clone()),
        name: "ci",
        prefix: "nak",
        scopes: ["docs.read"],
        ttl_secs: 3600u64,
    },
    1_700_000_200u64)?
let principal = engine.verify_api_key(presented, 1_700_000_210u64)?
```

**Rotate the MFA sealing key.** Factors sealed under a retired key keep verifying while that key is in the engine's retired-key ring. Add entries with `with_prev_mfa_key` (or `with_prev_mfa_keys` for a whole ring): the retired `key_id` must be 1–64 bytes and differ from the current `mfa_key_id`, the key must be 32 bytes, and re-adding a `key_id` replaces (and deduplicates) the existing entry.

```blood
let engine = engine.with_prev_mfa_key("mfa-key-2025-01", retired_key_bytes)?
let engine = engine.with_prev_mfa_keys([("mfa-key-2024-01", oldest_key_bytes)])?
```

Docs: [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../LICENSE.md)
