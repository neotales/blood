# neotales.auth

Tenant-scoped authentication and authorization for Blood applications:
Argon2id password hashing (PBKDF2 fallback), sessions, one-time proofs
(email verification, password reset, magic links, invitations, step-up),
API keys, service accounts, TOTP MFA with recovery codes, fail-closed
RBAC, an append-only audit log, and a unified offline JWT verifier
(HS256/384/512, EdDSA, ES256, ES384).

> **⚠ Pre-alpha, unaudited crypto.** Blood itself (`anomalyco/blood`) is
> pre-alpha with no compatibility guarantees before 1.0, and its crypto
> (`std.crypto`, `neotales.crypto`, `pkg/jwt`) is **unaudited — do not use
> this package for production secrets yet**. It is suitable for feature
> parity work, loopback testing, and staging pilots behind a production
> cutover gate (audited crypto decision + security review).

## Design

- **Zero network surface.** Deps are only `neotales.db`, `neotales.crypto`,
  `neotales.uuid`, and `jwt` (`.Blood`), with caps `[.Random, .Clock]`.
  No `http`, no `neotales.web`, no FFI. The same engine runs in CLIs,
  daemons, workers, and tests against `SqliteDb(":memory:")`.
- **One persistence port.** `AuthEngine` talks only to the `AuthStore`
  service. Provide `MemoryAuthStore` (tests) or `DbAuthStore` (any
  `neotales.db` dialect). Both honour the same store invariants
  (tenant isolation, `Conflict`/`NotFound` semantics, single-use
  consumption, monotonic MFA counter, capped newest-first audit reads).
- **Zero raw secrets at rest.** Sessions, proofs, invitation tokens,
  API-key secrets, and recovery codes are stored only as 32-byte
  **keyed BLAKE3 digests** — `blake3_keyed(blake3_derive_key(ctx, key),
  domain || 0x00 || raw)`, domain-separated per purpose (this two-step
  derivation is *not* wire-compatible with `vaelx-auth`'s 33-byte
  versioned digest format). TOTP seeds are
  AES-256-GCM sealed with the owning user id as AAD and a `key_id` for
  rotation. Raw values are returned to the caller **exactly once**.
- **Explicit time.** Every workflow takes `now` (Unix seconds, `u64`)
  from the caller — no ambient clock, deterministic tests.
- **Fail closed.** RBAC yields no authority without an *active*
  membership; JWT verification requires `exp` and an explicit algorithm
  allowlist; unknown-user sign-in pays a dummy Argon2id verify so
  rejection timing does not enumerate accounts.
- **Audit seam without a dependency.** `service AuditHook default
  AuditHook.None` receives a secret-free `AuditHookEvent` after each
  committed mutation. Bridge it to `neotales.audit` in the application
  (Wave 2 `neotales.auth.web`); this package never imports audit.
  Engine mutations also append to the store's own append-only
  `auth_audit` log (UPDATE/DELETE triggers abort on all dialects;
  `audit_events` reads newest-first, SQL-`LIMIT`-bounded at 1000).
  Audit persistence is best-effort: `Conflict`/`Db` from
  `append_audit` are swallowed so an audit-store outage cannot fail
  the underlying mutation — monitor the hook if you need strict
  delivery guarantees.
- **IDs are `str`.** UUIDv7 hyphenated text everywhere (portable across
  dialects; `neotales.uuid.Uuid` values never cross the store boundary).

## Quickstart (in-memory)

```blood
namespace app.main

fn demo() -> () needs { neotales.auth.AuthStore, neotales.auth.AuditHook, std.sys.Random, std.sys.Clock } fails { neotales.auth.AuthError } {
    // digest_key / mfa_key: 32-byte secrets from your vault (system-admin).
    let engine = neotales.auth.AuthEngine.new(digest_key, mfa_key, "mfa-key-2026-01")
    let tenant = engine.create_tenant("Acme", 1_700_000_000u64)?
    let user = engine.register(tenant.id, "ada@example.com", "correct horse battery staple", 1_700_000_010u64)?
    let raw = engine.issue_verify_email(user.id, 1_700_000_020u64)?  // email this once
    let _ = engine.verify_email(raw, 1_700_000_030u64)?
    match engine.sign_in(tenant.id, "ada@example.com", "correct horse battery staple", 1_700_000_040u64)? {
        .Session(issued) => {
            let session = engine.resolve_session(issued.token, 1_700_000_050u64)?
            // hand issued.token to the client cookie/header — never log it
        }
        .MfaRequired(challenge) => {
            // complete with engine.verify_mfa(challenge, code, now)
        }
    }
}

test "demo" {
    provide { neotales.auth.MemoryAuthStore, neotales.auth.AuditHook.None, std.sys.Random.Live, std.sys.Clock.Live } {
        demo()?
    }
}
```

With `PasswordHasher.default()` (m=19456, t=2) sign-in hashing takes
~50–200 ms. **Run password routes on a worker lane** (`BodyPlan.Worker`
+ `http.WorkerPool` at the web layer) — never block the HTTP reactor on
Argon2id or synchronous SQL. Tests use `PasswordHasher.fast_for_tests()`.

## SQL store (SQLite example; Postgres/MySQL/MSSQL identical shape)

```blood
provide {
    std.sys.MemFs, std.sys.Clock.Fixed,
    neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()),
    neotales.auth.DbAuthStore, neotales.auth.AuditHook.None,
    std.sys.Random.Live
} {
    neotales.auth.apply_auth_schema()?   // MigrationModule "vaelx_auth"
    // ... engine calls as above ...
}
```

`apply_auth_schema()` runs `auth_migration_module()` through
`neotales.db.MigrationRunner.apply_modules` (ledger = whatever your
runner is configured with; schema qualification is the app's choice).
DDL differences per dialect are identifier quoting, `IF NOT EXISTS`
support, and trigger syntax. Key/indexed columns are bounded where
the dialect requires it for `PRIMARY KEY`/`UNIQUE` legality
(MySQL `VARCHAR(255)`/`CHAR(64)` hex digests, MSSQL
`NVARCHAR(255)`/`CHAR(64)` instead of `TEXT`/`NVARCHAR(MAX)`);
digests are lowercase hex, timestamps `BIGINT` Unix seconds, booleans
0/1. MSSQL scripts emit `GO` batch separators and all
append-only triggers are dropped-if-exists first (idempotent
re-apply); the Postgres down script also drops the
`auth_audit_append_only()` function. **ClickHouse is unsupported**:
`auth_schema_sql(.Clickhouse)` is a comment-only no-op. Existing
deployments should re-apply the schema to pick up the
`auth_session.mfa_verified_at` and `auth_audit.user_name` columns
(reads tolerate their absence). Tables:
`auth_tenant`, `auth_user`, `auth_password`, `auth_session`,
`auth_one_time`, `auth_api_key`, `auth_service_account`, `auth_mfa`,
`auth_recovery_code`, `auth_role`, `auth_permission`,
`auth_role_permission`, `auth_membership`, `auth_membership_role`,
`auth_group`, `auth_group_member`, `auth_group_role`, `auth_invitation`,
`auth_invitation_role`, `auth_audit` (+ append-only triggers).

## Workflows (`AuthEngine`)

| Method | Returns | Notes |
|---|---|---|
| `create_tenant(name, now)` | `Tenant` | seeds roles `owner`, `admin`, `member` (no permissions) |
| `register(tenant_id, email, password, now)` | `User` | normalized email; `Conflict` on duplicate |
| `issue_verify_email(user_id, now)` / `verify_email(raw, now)` | `str` / `User` | single-use, attempt-capped |
| `sign_in(tenant_id, email, password, now)` | `SignInOutcome` | lockout after `failure_limit`; dummy verify for unknown users; `.MfaRequired(challenge)` when MFA enabled |
| `verify_mfa(challenge, code, now)` | `IssuedSession` | TOTP, 1-step skew, replay-guarded by stored counter |
| `verify_recovery_code(challenge, code, now)` | `IssuedSession` | single-use codes |
| `enroll_mfa(user_id, now)` / `confirm_mfa(user_id, code, now)` | `MfaEnrollment` / recovery codes | secret sealed, never stored raw; re-enroll overwrites an unconfirmed factor, `confirm_mfa` rejects disabled users, already-enabled factors, and `key_id` mismatches |
| `regenerate_recovery_codes(user_id, now)` | `Vec<str>` (10) | 128-bit codes (8 groups of 4 hex); invalidates previous set |
| `rotate_session(raw, now)` | `IssuedSession` | old token revoked atomically |
| `sign_out(raw, now)` / `resolve_session(raw, now)` | `()` / `Session` | `Revoked`/`Expired` fail closed |
| `list_sessions(user_id, current_id, now)` | `Vec<SessionInfo>` | digest-free summaries |
| `magic_link(tenant_id, email, now)` / `sign_in_with_magic_link(raw, now)` | `str` / `IssuedSession` | unknown emails get an unstored decoy token |
| `request_password_reset(...)` / `reset_password(raw, new_pw, now)` | `str` / `()` | reset revokes all sessions |
| `create_api_key_for(ApiKeyRequest)` / `create_api_key(tenant, user_id, sa_id, name, prefix, scopes, ttl, now)` | `(ApiKeySummary, presented)` | exactly one owner (typed `ApiKeyOwner.User`/`ServiceAccount`, or legacy empty-string sentinel); empty prefix = `nak`; presented shown once |
| `verify_api_key(presented, now)` | `ApiKeyPrincipal` | prefix-pinned, ct-verified, touches `last_used_at` |
| `revoke_api_key(tenant_id, key_id, now)` | `()` | |
| `create_service_account(tenant_id, name, now)` | `ServiceAccount` | owns keys independently of users |
| `invite(tenant_id, email, role_ids, now)` | `(Invitation, raw)` | roles must belong to the tenant |
| `accept_invitation(raw, user_id, now)` | `Membership` | invitee must already be registered with that email |
| `check_permission(tenant_id, user_id, perm)` / `check_role(...)` | `bool` | fail-closed; `fails { AuthError }` on store errors other than no-membership |

Policy (`AuthPolicy.default()`): 24h sessions, 5 failures → 15 min
lockout, 30 min proofs, 5 proof attempts, verified email not required
(set `require_verified: true` to enforce).

## Passwords

- `PasswordHasher.hash(password) -> str` — Argon2id PHC:
  `$argon2id$v=19$m=19456,t=2,p=1$<salt-b64>$<hash-b64>` (stdlib
  `std.crypto.argon2id`, 16-byte CSPRNG salt, 32-byte output).
- `PasswordHasher.hash_pbkdf2(password) -> str` — fallback encoding
  `$pbkdf2-sha256$i=210000$...` via `neotales.crypto.pbkdf2_hmac_sha256`.
- `PasswordHasher.verify(password, encoded) -> bool` dispatches on the
  prefix and compares with `std.crypto.ct_eq`; internal buffers are
  `std.mem.volatile_zero`ed. Malformed encodings fail with `Crypto`.
- `needs_rehash(encoded)` flags PBKDF2 hashes and below-cost Argon2id;
  `sign_in` rehashes transparently on success.
- `verify_dummy_password(password) -> bool` (always `false`) for
  unknown/locked accounts. The dummy PHC is synthesized at the
  configured hasher's `m`/`t`/`p` costs, so unknown-user rejection
  tracks a real verify at the configured cost.
- `AuthEngine.try_new(digest_key, mfa_key, mfa_key_id)` validates
  32-byte keys, a 1–64-byte `mfa_key_id`, and `AuthPolicy.validate()`
  (all lifetimes/limits non-zero); `AuthEngine.new` stays infallible
  for compatibility and trusts its inputs. Stored PHC costs are
  bounded (`MAX_ARGON2_*`) before any KDF work.

## JWT verification (offline, no network)

```blood
let verifier = neotales.auth.JwtVerifier.with_algorithms(
    [neotales.auth.VerifierKey { kid: "2026-01", alg: .ES256, material: sec1_uncompressed_65_bytes }],
    [.ES256, .HS256])
let claims = verifier.verify(token, now_unix)?  // exp required
```

- `HS256/384/512` + `EdDSA` delegate to `pkg/jwt` with the key's
  algorithm pinned; `ES256/ES384` verify via
  `neotales.crypto.p256`/`p384` `verify_prehash` over SHA-256/384.
- The allowlist is checked **before** signature work; `alg: none`,
  unknown algs, and alg/key mismatches (downgrade) fail with
  `UnsupportedAlg`. `exp <= now` fails with `Expired`; missing `exp`,
  future `nbf`/`iat`, bad signatures, and unknown `kid` fail with
  `InvalidToken`.
- Every algorithm goes through the same strict pre-parse: size
  limits (`MAX_JWT_*`) are enforced before decoding any segment
  (header included), UTF-8 is strict, duplicate JSON keys and
  trailing garbage fail, `crit`/`b64`/`zip`/`enc` headers fail,
  `alg`/`kid` must be strings, and `exp`/`nbf`/`iat` must be
  non-negative integers (negative/float values fail rather than
  being treated as absent). Array `aud` values are preserved in
  `VerifiedToken.aud`; the token's original `kid` is preserved
  (duplicate verifier `kid`s fail closed). Clock skew is opt-in via
  `JwtVerifier.with_clock_skew(v, secs)` (default `0`). The verifier
  does **not** check `iss`/`aud`/`token_use` — callers must.
- Signing helpers JSON-escape `kid` and always emit `"typ":"JWT"`.
- Key material: HMAC secret (HS*), 32-byte public key (EdDSA), SEC1
  uncompressed point (ES256 65 B / ES384 97 B). Fetch JWKS in the app
  (Wave 2 `neotales.auth.oidc`) — this verifier never touches the network.
- Test minting helpers: `sign_hs256`, `sign_hs384`, `sign_hs512`,
  `sign_eddsa`, `sign_es256`, `sign_es384`, `eddsa_public_material`.

## RBAC

Authority = active membership → (direct roles ∪ group roles) →
permissions (`evaluate_access` in `rbac.blood`, also used by both
stores). Seeded role names carry **no** permissions until granted.
Everything is tenant-scoped: cross-tenant role/permission/group ids
are treated as not found. Manage the catalog through `AuthStore`
(`create_role`, `create_permission`, `grant_role_permission`,
`create_group`, `add_group_member`, `grant_group_role`,
`create_membership`, `grant_membership_role`, …).

## Privacy

`privacy.blood` ports the Rust masking rules (`redact_email`,
`redact_user_name`, `format_email_for_log` with `PiiLogMode`,
`truncate_ip` to /24 or /48, `format_ip_for_audit` with `AuditIpMode`,
`erased_email_for_user`) plus secret masks (`mask_password_hash`,
`mask_token`, `mask_api_key`, `mask_secret`). Audit events are
secret-free by construction; emails in events are already redacted.

## Errors

`AuthError` is unit-only (nothing secret or internal can leak through
it): `InvalidCredentials`, `Locked`, `Unverified`, `Expired`,
`Revoked`, `MfaRequired`, `Forbidden`, `NotFound`, `Conflict`,
`RateLimited`, `InvalidToken`, `UnsupportedAlg`, `Crypto`, `Db`.

## Known residuals

- MFA failure budgeting is per-step-up-proof (`max_proof_attempts`),
  not account-level lockout: minting a fresh challenge needs a
  valid password first, but does reset the per-proof budget.
- Multi-step `DbAuthStore` writes are not wrapped in SQL
  transactions (this layer requires only `Db`, no `TxDb` provider);
  `db_rotate_session`, `db_create_user`, and `db_create_invitation`
  compensate with deletes on failure. Single statements that must
  be atomic (failure counter, recovery spend, proof consume, MFA
  counter) are atomic in SQL.
- `accept_invitation` rejects disabled users but does not require
  `email_verified` (invitation possession + tenant/email match are
  the gates); operators needing verified-email-only joins should
  gate before calling.
- Sessions carry `mfa_verified_at`; password-only and magic-link
  sessions have it `None`. `confirm_mfa` does not revoke
  pre-enrollment sessions itself (the web layer rotates them).

## Deferred / out of scope

- Legacy bcrypt (`$2a$`/`$2b$`) verification — `neotales.crypto` has
  `bcrypt_pbkdf`, not OpenBSD bcrypt; verify legacy hashes at the app
  boundary and rehash on login if needed.
- Passkeys/WebAuthn, social sign-in, and OIDC IdP/RP flows — Wave 2
  (`neotales.auth.oidc`, tables reserved in the Rust schema, not here).
- HTTP wiring (cookies, guards, routes) — Wave 2 (`neotales.auth.web`).
- Digest-key rotation: rotating `digest_key` invalidates all stored
  digests (sessions/proofs/keys); plan re-issuance accordingly. MFA
  keys rotate safely via `key_id` (re-seal with `replace_mfa`).

## Tests

```sh
blood check
blood test lib/auth/
blood lint lib/auth   # 0 findings under lib/auth/
```

`blood test lib/auth/` runs 103 tests (32 in `neotales.auth`, plus
`neotales.auth.oidc`/`neotales.auth.web`, whose APIs this package
keeps compatible). The one lint allowance is in the workspace-root
`blood-lint.json`: `swappable_str_params` for the legacy
`create_api_key` string-parameter wrapper retained for
oidc/web caller compatibility (prefer the typed
`create_api_key_for`).

`src/auth_tests.blood` (32 tests) covers PHC/PBKDF2 roundtrips and
cost bounds, lockout + dummy verify, BLAKE3 digest domain
separation, RFC 4226/6238 vectors with skew + replay + saturated
counters, AES-GCM sealing, 128-bit recovery codes, privacy/IPv6
masking edges, tenant-isolated RBAC, disabled/key-id/confirm/reset
guards, JWT HS/EdDSA/ES256/ES384 + `alg:none`/downgrade/`crit`/
duplicate-key/trailing-garbage/negative-and-float-claim rejection,
array-`aud` preservation, clock skew, and Memory +
`SqliteDb(":memory:")` conformance (including append-only
`auth_audit` triggers, newest-first bounded audit reads with
`user_name`, and missing-row `NotFound` parity), plus DDL snapshots
for SQLite/Postgres/MySQL/MSSQL/ClickHouse.
