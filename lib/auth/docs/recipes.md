# Recipes

Every constructor and method below is exported by `lib/auth/src/` (verify
with `blood map --sig --in lib/auth`). `lib/auth` has no subpackage
surprises: the OIDC and web seams are separate packages,
`neotales.auth.oidc` and `neotales.auth.web`, documented there.

## Set up the engine

`AuthEngine` is stateless apart from its keys. Store calls go through the
provided `AuthStore` service and audit calls through `AuditHook`. Timestamps
are explicit Unix seconds on every call, so tests are deterministic. Raw
tokens are returned once and stored only as digests.

```blood
let engine = neotales.auth.AuthEngine.new(digest_key, mfa_key, "mfa-key-2026-01")
let tenant = engine.create_tenant("Acme", 1_700_000_000u64)?
let user = engine.register(tenant.id, "ada@example.com", "s3cret-password", 1_700_000_010u64)?
```

In a running app, provide the store and hook at the root:

```blood
provide { neotales.auth.MemoryAuthStore, neotales.auth.AuditHook.None, std.sys.Random.Live, std.sys.Clock.Live, crypto.Unaudited } {
    let engine = neotales.auth.AuthEngine.new(digest_key, mfa_key, "mfa-key-2026-01")
}
```

`DbAuthStore` is the database-backed layer (needs `neotales.db.Db`);
`apply_auth_schema()` creates its tables. `AuthEngine.try_new(...)` is the
fallible constructor; `new` panics on invalid key material in tests, so
prefer `try_new` at startup boundaries.

## Sign in, handle MFA, resolve and rotate a session

```blood
match engine.sign_in(tenant.id, "ada@example.com", "s3cret-password", 1_700_000_040u64)? {
    .Session(issued) => {
        let session = engine.resolve_session(issued.token, 1_700_000_050u64)?
        assert session.is_live(1_700_000_050u64)
        let rotated = engine.rotate_session(issued.token, 1_700_000_060u64)?
    }
    .MfaRequired(challenge) => {
        let issued = engine.verify_mfa(challenge, totp_code, 1_700_000_070u64)?
        let by_recovery = engine.verify_recovery_code(challenge, recovery_code, 1_700_000_080u64)?
    }
}
```

`SignInOutcome` has exactly two variants: `.Session(IssuedSession)` and
`.MfaRequired(str)` where the string is the raw challenge token.
`IssuedSession.token` is the raw bearer value (show once, never log);
`IssuedSession.session` is the stored row.

## Enrol in MFA

```blood
let enrollment = engine.enroll_mfa(user.id, 1_700_000_100u64)?
// enrollment.secret_base32: show once to the user, never store raw
// enrollment.otpauth_uri:   provisioning URI for authenticator apps
let secret_bytes = std.enc.base32_decode_vec(
    std.bytes.of_str(enrollment.secret_base32),
    std.enc.Base32.StandardNoPad)?
let codes: Vec<str> = engine.confirm_mfa(user.id, neotales.auth.totp(secret_bytes.clone(), 1_700_000_110u64)?, 1_700_000_110u64)?
assert codes.len() == 10u64
```

`confirm_mfa` returns the 10 recovery codes once. `totp(secret, now)` and
`hotp(secret, counter, digits)` are also exported directly, along with
`verify_totp` and `verify_hotp` (replay-safe: pass the last used counter).
`seal_secret` and `open_secret` store the TOTP secret encrypted under the
MFA key.

## Issue and verify API keys

```blood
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
assert presented.starts_with("nak_")
let principal = engine.verify_api_key(presented, 1_700_000_210u64)?
assert principal.scopes == ["docs.read"]
assert principal.user_id == .Some(user.id.clone())
engine.revoke_api_key(tenant.id, summary.id, 1_700_000_220u64)?
```

`ApiKeyOwner` also has `.ServiceAccount(id)`. Create service accounts with
`engine.create_service_account(tenant_id, name, now)`. API-key principals
carry scopes only, never the owner's roles.

## Check roles and permissions

```blood
assert engine.check_role(tenant.id, user.id, "admin")?
assert engine.check_permission(tenant.id, user.id, "reports:read")?
```

For pure evaluation without the store, `evaluate_access(...)` folds
memberships, direct roles, groups and role permissions into an
`EffectiveAccess`, and `require_role` / `require_permission` fail with
`AuthError` when the check misses. `SEEDED_ROLES` is `["owner", "admin",
"member"]` (`seeded_roles()`, `is_seeded_role(name)`).

## Prove an email, reset a password, invite

```blood
let verify_token = engine.issue_verify_email(user.id, 1_700_000_300u64)?
let verified_user = engine.verify_email(verify_token, 1_700_000_310u64)?
let reset_token = engine.request_password_reset(tenant.id, "ada@example.com", 1_700_000_320u64)?
engine.reset_password(reset_token, "new-password-456", 1_700_000_330u64)?
let (invitation, raw_invite) = engine.invite(tenant.id, "bob@example.com", [role_id], 1_700_000_340u64)?
let membership = engine.accept_invitation(raw_invite, bob_user_id, 1_700_000_350u64)?
```

`issue_proof(user_id, purpose, now)` mints a one-time proof for
`OneTimePurpose` values; `magic_link(tenant_id, email, now)` returns a raw
magic-link token and `sign_in_with_magic_link(raw, now)` redeems it. All
one-time values are shown once and stored as keyed digests.

## Hash and verify passwords

```blood
let hasher = neotales.auth.PasswordHasher.default()
let encoded = hasher.hash(password_bytes)?
assert hasher.verify(password_bytes, encoded)?
assert !hasher.needs_rehash(encoded)
```

`PasswordHasher.fast_for_tests()` and `.pbkdf2()` / `hash_pbkdf2` are for
tests and legacy migration. `verify_dummy_password` runs a dummy verify so
unknown-user sign-in paths cost the same work as real ones.

## Verify an offline JWT

The verifier requires an explicit algorithm allowlist and an `exp` claim.
Algorithms: `.HS256`, `.HS384`, `.HS512`, `.EdDSA`, `.ES256`, `.ES384`.

```blood
let verifier = neotales.auth.JwtVerifier.with_algorithms(
    [neotales.auth.VerifierKey { kid: "2026-01", alg: .ES256, material: sec1_uncompressed_65_bytes }],
    [.ES256, .HS256])
let claims = verifier.verify(token, now_unix)?
assert claims.has_scope("reports:read")
```

`JwtVerifier.only(keys, alg)` pins one algorithm. `.with_clock_skew(v,
secs)` widens the accepted window. `sign_hs256`, `sign_es256`,
`sign_es384` and `sign_eddsa` mint tokens for tests and issuers.
