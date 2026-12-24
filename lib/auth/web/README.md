# neotales.auth.web

The HTTP seam joining [`neotales.auth`](../README.md) (engine, store,
offline JWT verifier), [`neotales.web`](../../web/README.md) (routing,
typed context, CSRF, cookies), and [`neotales.audit`](../../audit/README.md)
(the pipeline): credential resolution with explicit precedence, handler
guards, cookie-mutation CSRF with a clean API-key/Bearer exemption,
relocatable auth and admin route mounts, worker-flagged blocking
routes, and the `VaelxAuditHook` bridge that forwards engine audit
events into an `AuditPipeline`.

> **⚠ Pre-alpha, unaudited crypto.** Blood (`anomalyco/blood`), its
> crypto/TLS, `pkg/http`, and `pkg/jwt` are pre-alpha and unaudited —
> **do not use this package for production secrets yet**. Suitable for
> feature parity, loopback testing, and staging pilots behind a
> production cutover gate.

## Design

- **One seam, three stable neighbours.** `neotales.auth` keeps zero
  network surface and `neotales.web` keeps zero auth surface; this
  package is the only place they meet (plus `neotales.audit` through
  the hook bridge). Deps: `neotales.auth`, `neotales.web`,
  `neotales.audit`, `neotales.uuid`, `http` (`.Blood`).
- **Fail closed, in precedence order.** The first credential that is
  *present but invalid* rejects the request — the guard never falls
  through to a weaker credential (a bad API key plus a valid session
  cookie is a `401`, not a session login).
- **Secret-free errors and principals.** `AuthError` → `WebError`
  mapping uses fixed per-variant messages; `AuthPrincipal` carries no
  token, digest, or hash. `/me` never returns digests.
- **Blocking work is worker-flagged.** Every mounted route carries
  `BodyPlan.Worker` (Argon2id, SQL); see the worker recipe below and
  the shareable-handler constraint in `src/worker.blood`.
- **Explicit time.** `AuthWebConfig.fixed_now` pins the auth clock in
  tests; `0` reads `Clock.wall()` (never the monotonic clock).

## Credential precedence

| # | Credential | Recognised as | On failure |
|---|---|---|---|
| 1 | `X-API-Key` header (configurable) | API key (`verify_api_key`) | `401`, no fallthrough |
| 2a | `Authorization: Bearer <v>` where `<v>` starts with a configured `bearer_api_key_prefixes` entry (checked *before* the dot test, so dotted prefixes work), or `<v>` has no `.` and no prefixes are configured | API key | `401`, no fallthrough |
| 2b | `Authorization: Bearer <jwt>` (dotted, no prefix match) | JWT via the configured offline `JwtVerifier` (configured `iss`/`aud` enforced; `sub` and `tenant_id` claims required, never synthesized) | `401`/`403`, no fallthrough |
| 3 | Session cookie (`cookie_name`, default `neotales_auth_session`) | `resolve_session` (expired/revoked/disabled/locked fail closed) | `401` |

No credential at all is `401 authentication required`. A resolved
principal whose tenant differs from `expected_tenant_id` (when set) is
`403 tenant mismatch`. Duplicate `Authorization`/API-key headers, a
present-but-blank API-key header, and present-but-malformed
`Authorization` values (empty/tab-separated/multi-token bearer,
non-Bearer schemes) all reject `401` — extraction never falls through
to a weaker credential (`credentials_from_ctx_checked`); multiple
`Cookie` lines are joined and scanned.

JWT principals carry their `scope` entries as permissions and require
non-empty `sub` and `tenant_id` claims; a locally-known disabled or
locked subject is rejected. Self-asserted `roles`/`permissions`/
`mfa_verified` claims are honoured only with
`trust_jwt_privilege_claims: true` (default off — a valid signature
proves issuance, not privilege). Session principals derive roles and
permissions from `AuthStore.effective_access`; `mfa_verified` is a
property of *that session* (issued at/after factor enablement via
challenge completion), never retroactively granted to pre-enrollment
password sessions. API-key principals carry exactly their key scopes
— never their owner's RBAC roles or permissions — and never
`mfa_verified`; `require_admin` always denies API keys.

Error mapping (`web_error_from_auth`, all messages fixed strings):
`InvalidCredentials`/`Expired`/`Revoked`/`InvalidToken`/`UnsupportedAlg`/
`NotFound` → `401`; `Locked` → `401 "account locked"`; `Unverified`/
`MfaRequired`/`Forbidden` → `403`; `Conflict` → `409`; `RateLimited` →
`429` (60 s); `Crypto`/`Db` → `500` (redacted at render).

## Quickstart

```blood
namespace app.main

fn auth_cfg() -> neotales.auth.web.AuthWebConfig {
    // digest_key / mfa_key: 32-byte secrets from your vault (system-admin).
    let engine = neotales.auth.AuthEngine.new(digest_key, mfa_key, "mfa-key-2026-01")
    neotales.auth.web.AuthWebConfig {
        engine,
        jwt_verifier: Option.Some(verifier),          // offline JwtVerifier
        csrf: neotales.web.CsrfConfig { secret: csrf_secret },
        cookie_secure: true,                            // keep behind TLS
    }
}

fn main() fails { std.sys.IoError, http.RouteConflict, std.os.Errno } {
    let web = neotales.web.WebConfig {
        csrf: neotales.web.CsrfConfig { secret: csrf_secret },
        cookie_secret: cookie_secret,
    }
    provide { std.sys.Host,
              neotales.auth.web.AuthWebApp(auth_cfg()),
              neotales.web.AsExchange(web),
              neotales.web.SessionStore.Memory,
              neotales.web.EventSink.None, neotales.web.AuditEventHook.None,
              neotales.auth.DbAuthStore, neotales.auth.AuditHook.None } {
        neotales.web.serve_web(8080)?
    }
}
```

`AuthWebApp(cfg)` mounts the auth routes at `cfg.auth_prefix`
(default `/auth`, ids from `cfg.auth_base_id`) and, when
`cfg.mount_admin`, the admin routes at `cfg.admin_prefix`
(`/admin`). Hand-written apps that mount at several prefixes call
`mount_auth_routes(group, mut router, cfg, base_id)` /
`mount_admin_routes(...)` in `register` and
`dispatch_auth_route(mut ctx, cfg, base_id)` /
`dispatch_admin_route(...)` in `handle_ctx` (route-id offsets
`RT_*`/`ADM_*` are exported constants).

## Routes

Auth (`mount_auth_routes`): `POST /register` (`201`),
`POST /sign-in` (`200` + session cookie, or `{"mfa_required":true,
"challenge":…}`), `POST /sign-out` (`204` + clearing cookie; a
cookie-session operation), `GET /me`, `POST /sessions/rotate`,
`POST /verify-email`, `POST /magic-link` (`202`),
`POST /reset-password` (request: `202`; redeem with
`{token,new_password}`: `204` + clearing cookie), `POST /mfa/enroll`,
`POST /mfa/verify` (`{challenge,code}` completes a sign-in challenge —
dispatched by code shape, 6 digits → TOTP, otherwise recovery code,
exactly one attempt recorded; `{code}` authenticated confirms
enrollment, revokes the user's other sessions, rotates the confirming
cookie session, and returns recovery codes once), `POST /api-keys`
(`201`, presented secret shown once in `api_key`), `GET /api-keys`,
`DELETE /api-keys/{id}` (`204`).

Key management is least-privilege: API-key principals can never mint
or delete keys (`403`). `POST /api-keys` requires non-empty scopes
(no `*`, inside `api_key_allowed_scopes` when configured; bearer
callers are attenuated to their token permissions) and a positive
`ttl_secs` within `api_key_max_ttl_secs` (default cap 30 days).

Tenant comes from the body (`tenant_id`) for pre-auth routes, falling
back to `cfg.default_tenant_id`; when `expected_tenant_id` is set it
is enforced on those pre-auth routes (and against redeemed proof
tenants) before any engine work — a tenant-pinned mount never serves
another tenant. Authenticated routes always use the principal's
tenant. Bodies are JSON; missing/invalid JSON is `400`, missing
fields are `400`, validation failures are `400`/`404`/`409`, engine
credential failures map per the table above.

Admin (`mount_admin_routes`, every route requires `admin`/`owner`
except invitation acceptance): `GET /users` (lookup by `?email=` /
`?id=`, else the caller — `AuthStore` has no enumeration port),
`POST /invitations`, `POST /invitations/accept` (any authenticated
user; engine enforces invitee match), `POST /roles/assign`
(`{user_id, role_id}` or `{user_id, role_name}`), `GET /audit`
(`?limit=` ≤ 1000, the store's append-only log).

Proof-token responses (`/magic-link`, `/reset-password` request,
`/invitations`) carry the raw one-time token **only** when
`cfg.expose_proof_tokens` is `true` — development/tests only.
Production delivers proofs out-of-band (email) with it `false`.

## Guards and CSRF

Pure guards over a resolved principal: `require_auth`,
`require_role(p, role)`, `require_any_role(p, roles)`,
`require_permission(p, perm)`, `require_scope(p, scope)` (the
least-privilege check for API-key principals),
`require_tenant(p, tenant)`, `require_mfa(p)`, `require_admin(p)` —
plus `*_ctx` variants that resolve from a `neotales.web.Ctx` first,
and `optional_principal_from_ctx` (`None` only when no credential is
present at all). Missing role/permission/tenant/MFA is `403`; no
credential is `401`.

CSRF is decided here, not by the spine (mounted routes set the spine
CSRF/session mask off): `enforce_cookie_csrf(ctx, cfg, principal)`
runs the full `neotales.web.csrf_check` double-submit +
`Origin`/`Sec-Fetch-Site` validation **only** for session-cookie
principals. API-key and Bearer-JWT principals bypass it cleanly —
those credentials are not ambient, so a cross-site form cannot attach
them. Pre-auth mutations (sign-in, register, proof requests) call
`enforce_origin(ctx, cfg)` before parsing the body: `cross-site` or
`same-site` fetch, or an `Origin` that does not match
`cfg.csrf.canonical_origin` (when set) / the `Host` header (absent
`Host` fails closed) → `419`.

Every mounted-route response is non-cacheable: `Cache-Control:
no-store`, `Pragma: no-cache`, `Vary: Authorization, Cookie,
<api_key_header>`, and `WWW-Authenticate: Bearer` on `401`s.

Session cookie helpers: `auth_cookie_header(cfg, token)` /
`clear_auth_cookie_header(cfg)` — `HttpOnly`, `Secure` and
`SameSite=Lax` (or `Strict` with `cookie_strict`), configured `Path`,
optional `Max-Age`. The mounted handlers attach them for you.

## Audit bridge (`VaelxAuditHook`)

`neotales.auth.AuditHook` events are secret-free; the bridge maps
them to `neotales.audit.AuditRecord`s (outcome mapping with
unknown → `Error`, metadata `source: "neotales.auth"`, event id kept
when it parses as a UUID) and emits through your `AuditPipeline`, so
privacy (applied after enrichment), bounds, and the hash chain apply
unchanged. The bridge stamps an ambient W3C context parsed from a
`traceparent` (inbound span → parent) onto every record.

```blood
let pipe = neotales.audit.AuditPipeline.new(Option.None, [sink], [], config)?
let bridge = neotales.auth.web.VaelxAuditBridge.from_traceparent(pipe, traceparent, tracestate, "my-service")
defer bridge.release()
provide { ..., neotales.auth.web.VaelxAuditHook(bridge.share()) } {
    // engine events now land in the pipeline; inspect anytime with
    // bridge.records(0u64) / bridge.record_count(0u64)
}
```

The hook layer needs a `neotales.db.Db` layer beside it (pipeline
sinks may need `Db` statically) plus clock/random. Delivery failure
fails the hook with `AuthError.Db` unless every dispatched sink
accepted the record — including rejections a lenient
(`fail_on_sync_error: false`) pipeline reports only per-sink; the
engine treats hook delivery as best-effort (`emit_audit` never breaks
authentication traffic). Handlers forwarding their own events (for
example `POST /admin/roles/assign`, which emits `auth.role.granted`
with masked actor email, truncated client IP, and user-agent) use
`forward_event_with(bridge, event, otel, ip, user_agent)` for
per-request context instead of mutating the shared ambient otel.

## WorkerPool recipe

All mounted routes are `BodyPlan.Worker` — assert with
`router.flags_for(id)` / `compiled.policy(id)` (see tests). Loopback
dispatch runs them inline; a live reactor dispatches to
`http.WorkerLane.FromPool(pool)` when a `WorkerHandler` is wired.
Today `http.WorkerHandler` is *shareable* while `Exchange`/`WebApp`/
`AuthStore`/`AuditHook` are not, so a delegating handler layer is
rejected by the compiler (`layer_service_mismatch`, verified — see
`src/worker.blood`); live worker routes answer `501` fail-closed
rather than stalling the reactor until those services become
shareable. The reusable half:

```blood
let pool = neotales.auth.web.new_auth_worker_pool(4u64)?
defer pool.release()
provide { std.sys.Host, MyApp, neotales.web.AsExchange(cfg),
          http.WorkerLane.FromPool(pool.share()) } {
    // fork neotales.auth.web.run_auth_worker_pool(pool.share())
    // in a tasks scope beside neotales.web.serve_web(8080)?
}
```

## Zero-socket e2e test template

```blood
test "sign-in then me" {
    let wcfg = neotales.web.WebConfig {
        csrf: neotales.web.CsrfConfig { secret: "test-csrf-secret" },
        cookie_secret: "test-cookie-secret",
    }
    provide { AuthTestApp, neotales.web.AsExchange(move wcfg),
              neotales.web.SessionStore.Memory, neotales.web.EventSink.None,
              neotales.web.AuditEventHook.None,
              neotales.auth.MemoryAuthStore, neotales.auth.AuditHook.None,
              std.sys.Random.Live, std.sys.Clock.Fixed } {
        let client = neotales.web.TestClient.new()?
        let tenant = setup_tenant()?   // engine.create_tenant(...).id
        let signin = client.call(http.TestReq.post("/auth/sign-in")
            .body_json("{\"tenant_id\":\"${tenant}\",\"email\":\"ada@example.com\",\"password\":\"...\"}"))
        assert signin.status == 200u16
        let cookie = extract_cookie(signin, "neotales_auth_session")  // from Set-Cookie
        let me = client.call(http.TestReq.get("/auth/me").header("Cookie", "neotales_auth_session=${cookie}"))
        assert me.status == 200u16
    }
}
```

Cookies are not carried between calls: extract `Set-Cookie` values
(`res.headers_all("Set-Cookie")`) and replay them explicitly. A CSRF
token for cookie mutations comes from any spine route with the CSRF
mask on (the tests mint at `GET /csrf-token` returning
`ctx.csrf_token()`); replay it as `X-CSRF-TOKEN` plus the
`neotales_csrf` cookie. Pin `AuthWebConfig.fixed_now` for deterministic
auth time and use `PasswordHasher.fast_for_tests()` engines in tests.

## Errors and invariants

- Present-but-invalid credential ⇒ reject; never downgrade precedence.
- Tenant mismatch ⇒ `403`, even for otherwise valid credentials.
- `GET /users` is lookup-or-self (no enumeration port in `AuthStore`).
- `POST /sign-out` and `POST /sessions/rotate` are cookie-session
  operations (`401` without the cookie, `403` for rotate under a
  non-cookie principal; rotating a pre-enrollment session after MFA
  is enabled is `403` — rotation never launders MFA status).
- Call `AuthWebConfig.validate()` at startup. Production mounts with
  a JWT verifier must set `expected_issuer`, `expected_audience`,
  and `expected_tenant_id`; set `jwt_expectations_required: true`
  to fail closed at resolution time when they are missing.
- Keys/secrets arrive via `AuthWebConfig`, `CsrfConfig.secret`, and
  `WebConfig` at the app root — never hardcode them in fixtures beyond
  obvious test values, and never read credentials here (hand reads to
  `system-admin`).

## Tests

```sh
blood check
blood test lib/auth/web/
blood lint lib/auth/web/
```

`src/auth_web_tests.blood` (29 tests) covers guard precedence and
fail-closed fallthrough (duplicate/blank/malformed credential
headers, multi-`Cookie` joining), expired/revoked/locked/tenant-
mismatch, disabled-user and JWT claim rules (`sub`/`tenant_id`
required, privilege-claim trust opt-in, iss/aud), API-key
least-privilege (scopes only, no owner RBAC, mint/delete denial,
allowlist/TTL/attenuation), pre-enrollment sessions never gaining
MFA-verified status (confirmation revokes + rotates), require_*
guards incl. `require_scope`, cookie formatting, cache headers
(`no-store`/`Vary`/`WWW-Authenticate`), the full HTTP flow with CSRF
`419` vs API-key/Bearer bypass, JWT-over-cookie precedence, session
rotation, Origin enforcement (canonical origin, fetch-site, tenant
pinning on pre-auth routes), verify-email/magic-link/reset, the MFA
HTTP lifecycle incl. single-attempt shape dispatch and recovery on
the last attempt, dual-prefix relocatable mounts, admin RBAC +
tenant isolation + role-grant audit events, `BodyPlan.Worker`
assertions, `VaelxAuditHook` forwarding with per-call context,
traceparent + privacy redaction (masked email `a**@…`, `/24`
truncation) and sink-rejection verdicts, config validation and
overflow-safe route ranges, and a `SqliteDb(":memory:")` end-to-end
pass.
