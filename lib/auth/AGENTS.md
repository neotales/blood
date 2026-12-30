# neotales.auth — agent guide

Blood auth library (`lib/auth/`, `namespace neotales.auth`). Read
`README.md` first; this file is the copy-pasteable contract.

## Hard rules

- **Pre-alpha unaudited crypto.** Never present this as production-ready.
- **Zero raw secrets at rest or in logs.** Tokens/API-key secrets/recovery
  codes are returned once and stored only as keyed BLAKE3 digests
  (`token_digest`); TOTP seeds only AES-GCM-sealed (`seal_secret`).
  Never format a password hash, digest, token, or secret into errors,
  audit events, or `Show` output. `AuthError` is unit-only by design.
- **Zero network deps.** Package deps: `neotales.db`, `neotales.crypto`
  (caps `[.Random]`), `neotales.uuid` (caps `[.Random, .Clock]`),
  `jwt` (`.Blood`); package `caps: [.Random, .Clock]`. Do not add
  `http`, `neotales.web`, `neotales.audit`, or FFI deps. Tests add
  `neotales.db.sqlite` via `test_deps`.
- **Explicit time.** Every workflow takes `now: u64` (Unix seconds).
  Never read `std.sys.Clock` inside the engine except id generation
  (`new_id` needs Random+Clock).
- **Blocking work off the reactor.** Argon2id/PBKDF2 and SQL are
  synchronous; web routes must use `BodyPlan.Worker`/`WorkerPool`.
  In tests use `PasswordHasher.fast_for_tests()`.
- **Keys come from the vault, by name only.** `digest_key` (32 B) and
  `mfa_key` (32 B) + `mfa_key_id` are constructor inputs. Never hardcode
  key bytes, hostnames, or DSNs here; never read a credential — hand
  secret reads to `system-admin`. Rotating `digest_key` invalidates all
  digests; MFA keys rotate via `key_id` + `replace_mfa`.
  `verify_mfa`/`confirm_mfa` resolve `factor.key_id` against the
  current `mfa_key_id` first, then the `mfa_prev_keys` retired-key
  ring (add entries with `AuthEngine.with_prev_mfa_key` /
  `AuthEngine.with_prev_mfa_keys`; a retired `key_id` must be 1–64
  bytes, differ from the current `mfa_key_id`, its key must be
  32 bytes, and re-adding a `key_id` replaces/deduplicates it).
  Sessions carry `mfa_verified_at` (`None` for password-only/magic-link).
  Recovery codes are 128-bit, 39 chars (`XXXX-`x8).

## Layout

| File | Contents |
|---|---|
| `src/error.blood` | `AuthError` (14 unit variants) + `describe` |
| `src/models.blood` | `Tenant`, `User`, `PasswordCredential`, `Session`, `OneTime(+Purpose)`, `ApiKey(Summary)`, `ServiceAccount`, `MfaFactor`, `RecoveryCode`, `Role`, `Permission`, `Group`, `Membership(Status)`, `Invitation`, `EffectiveAccess`, `AuthModules`, `AuditHookEvent`, `SEEDED_ROLES`, email helpers |
| `src/privacy.blood` | `PiiLogMode`, `AuditIpMode`, `redact_email/user_name`, `truncate_ip`, secret masks |
| `src/password.blood` | `PasswordHasher` Argon2id PHC + PBKDF2 fallback, `verify`, `needs_rehash`, `verify_dummy_password`, `DUMMY_PASSWORD_HASH` |
| `src/token.blood` | `issue_token/issue_api_key`, `token_digest`, `session_digest`, `one_time_digest`, `api_key_matches`, `new_id`, `random_bytes` |
| `src/mfa.blood` | `hotp/totp`, `verify_hotp/totp` (skew + replay counter), `seal_secret/open_secret`, recovery codes |
| `src/rbac.blood` | `evaluate_access` (fail-closed), `require_permission/role`, `seeded_roles/is_seeded_role` |
| `src/jwt_verify.blood` | `JwtVerifier`, `VerifierKey`, `VerifiedToken`, `sign_hs256/eddsa/es256/es384` |
| `src/audit_hook.blood` | `service AuditHook default AuditHook.None`, `emit_audit -> bool` |
| `src/store.blood` | `service AuthStore` + `MemoryAuthStore` layer (Shared mutex state) |
| `src/db_store.blood` | `DbAuthStore` layer over `neotales.db` (parameterized, hex digests) |
| `src/schema.blood` | `auth_migration_module()` (`"vaelx_auth"`), `auth_schema_sql(dialect)`, `apply_auth_schema()` |
| `src/service.blood` | `AuthEngine`, `AuthPolicy`, `IssuedSession`, `SignInOutcome`, `ApiKeyPrincipal`, `MfaEnrollment` |
| `src/auth_tests.blood` | 32 tests (see README) |

## Exact signatures (most-used)

```blood
AuthEngine.new(digest_key: Vec<u8>, mfa_key: Vec<u8>, mfa_key_id: str) -> AuthEngine
AuthEngine.try_new(digest_key: Vec<u8>, mfa_key: Vec<u8>, mfa_key_id: str) -> AuthEngine fails { AuthError }  // validates 32-byte keys + key_id 1-64 + policy
AuthEngine.with_prev_mfa_key(engine, key_id: str, key: Vec<u8>) -> AuthEngine fails { AuthError }  // retired-key ring entry; rejects key_id == current mfa_key_id; duplicate key_id replaces/deduplicates
AuthEngine.with_prev_mfa_keys(engine, ring: Vec<(str, Vec<u8>)>) -> AuthEngine fails { AuthError }  // bulk form; wipes ring keys (incl. already-inserted) on error exit
AuthEngine.create_tenant(engine, name: str, now: u64) -> Tenant needs { AuthStore, AuditHook, std.sys.Random, std.sys.Clock } fails { AuthError }
AuthEngine.register(engine, tenant_id: str, email: str, password: str, now: u64) -> User  // same needs/fails
AuthEngine.sign_in(engine, tenant_id: str, email: str, password: str, now: u64) -> SignInOutcome
AuthEngine.verify_mfa(engine, challenge_raw: str, code: str, now: u64) -> IssuedSession
AuthEngine.verify_recovery_code(engine, challenge_raw: str, code: str, now: u64) -> IssuedSession
AuthEngine.enroll_mfa(engine, user_id: str, now: u64) -> MfaEnrollment
AuthEngine.confirm_mfa(engine, user_id: str, code: str, now: u64) -> Vec<str>  // recovery codes
AuthEngine.rotate_session(engine, raw_token: str, now: u64) -> IssuedSession
AuthEngine.resolve_session(engine, raw_token: str, now: u64) -> Session needs { AuthStore }
AuthEngine.create_api_key_for(engine, request: ApiKeyRequest, now: u64) -> (ApiKeySummary, str)  // typed ApiKeyOwner.User/ServiceAccount
AuthEngine.verify_api_key(engine, presented: str, now: u64) -> ApiKeyPrincipal needs { AuthStore }
AuthEngine.check_permission(engine, tenant_id: str, user_id: str, permission: str) -> bool needs { AuthStore } fails { AuthError }
AuthEngine.invite(engine, tenant_id: str, email: str, role_ids: Vec<str>, now: u64) -> (Invitation, str)
AuthEngine.accept_invitation(engine, raw_token: str, user_id: str, now: u64) -> Membership
PasswordHasher.hash(h, password: [u8]) -> str needs { std.sys.Random } fails { AuthError }
PasswordHasher.verify(h, password: [u8], encoded: str) -> bool fails { AuthError }
JwtVerifier.verify(v, token: str, now_unix: u64) -> VerifiedToken fails { AuthError }
JwtVerifier.with_clock_skew(v, secs: u64) -> JwtVerifier  // opt-in leeway; default 0; iss/aud/token_use are NOT checked by verify
AuthStore.*  // see service definition in store.blood; all fail AuthError
apply_auth_schema() -> () needs { neotales.db.Db } fails { AuthError }
```

## Wiring templates

Memory (tests/dev):

```blood
test "flow" {
    provide { MemoryAuthStore, AuditHook.None, std.sys.Random.Live, std.sys.Clock.Live } {
        let engine = AuthEngine.new(digest_key, mfa_key, "k1")
        engine.hasher = PasswordHasher.fast_for_tests()
        // ...
    }
}
```

SQL (SQLite shown; any `neotales.db.Db` provider works):

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed,
    neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()),
    DbAuthStore, AuditHook.None, std.sys.Random.Live } {
    apply_auth_schema()?
    // ...
}
```

Bridge to `neotales.audit` later by providing a custom `AuditHook`
layer (post-commit, secret-free events; `emit_audit` is best-effort).

## Blood idioms that bite here

- `let` is mutable — never write `let mut`. Params: read borrow by
  default; `mut`/`move` at the **call site** (`mut x`), return-first
  signatures (`fn f(...) -> R needs { S } fails { E }`).
- String interpolation: `${expr}`; a literal `$` is `$$` — PHC strings
  must be written `"$$argon2id$$v=19$$m=..."`. `+` does not concat `str`.
- `.find()` **fails** with `std.NotFound` (not `Option`): use
  `try { .Some(s.find(x)?) } catch { std.NotFound { .. } => .None }`.
- No `as` casts (`x.to_u64()`), no bare `Some(x)` (`.Some(x)`),
  no slice patterns (`[first, ..]`): check `len()` + index.
- Closures are second-class (literals only, at the call site).
- Catch-all `_ => ...` arms trip `silent_catch` lint unless they
  re-fail (`_ => ?`) inside a `fails`-declared fn; name expected
  variants (`AuthError.NotFound => ...`) and add `_ => ?`.
- `blood check` at the workspace root also typechecks any package
  whose sources changed; run the gates below exactly.

## Anti-patterns

- Storing/logging a raw token, API-key secret, recovery code, password,
  or TOTP seed — anywhere, including tests fixtures and error strings.
- Verifying a JWT by trusting its header `alg` without the allowlist,
  or accepting `alg: none`/key-alg mismatches (downgrade).
- Sign-in paths that skip `verify_dummy_password` for unknown users.
- Returning store rows (digests) to clients — use `ApiKeySummary` /
  `SessionInfo` / `redact_*` masks.
- Running DDL implicitly: `DbAuthStore` never creates tables; call
  `apply_auth_schema()` (or the migration module) explicitly.
- Editing `lib/README.md` or root `AGENTS.md` for this package (the
  integrator owns the registry rows); keep changes inside `lib/auth/`
  except the root `package.lock` entry `blood pkg lock` maintains.

## Verification (must run, report exact output)

```sh
blood check
blood test lib/auth/
blood lint lib/auth    # 0 findings under lib/auth/
```

`blood test lib/auth/` runs auth + oidc + web (103 tests at last
count); keep `neotales.auth.oidc`/`neotales.auth.web` compiling —
they consume `JwtVerifier.only/with_algorithms`, `sign_es256/384`,
`create_api_key_for`, and `Session` fields.

Commit on the task branch (never `main`/`master`; default branch is
`dev` upstream). Deferred: bcrypt verification, passkeys/WebAuthn,
social/OIDC IdP flows (Wave 2).
