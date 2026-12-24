# neotales.auth.web — agent guide

HTTP seam joining `neotales.auth` + `neotales.web` + `neotales.audit`
(`lib/auth/web/`, `namespace neotales.auth.web`). Read `README.md`
first (precedence table, CSRF rules, recipes); this file is the
copy-pasteable contract. Only edit inside `lib/auth/web/` (plus the
root `package.lock` entry `blood pkg lock` maintains).

## Hard rules

- **Pre-alpha unaudited crypto.** Never present as production-ready.
- **Fail closed in precedence order.** Present-but-invalid credential
  rejects (`401`/`403`); never fall through API key → JWT → cookie.
  Duplicate/blank/malformed credential headers reject too
  (`credentials_from_ctx_checked`). Tenant mismatch is `403` even
  for valid credentials, and `expected_tenant_id` is enforced on
  pre-auth routes before engine work.
- **API keys are least-privilege by construction.** Key principals
  carry their scopes only — never the owner's RBAC roles/permissions
  — and keys can never mint/delete keys. JWT privilege claims are
  honoured only with `trust_jwt_privilege_claims`; `sub` and
  `tenant_id` JWT claims are required, never synthesized.
- **No secret leakage.** `AuthPrincipal` carries no token/digest/hash;
  `web_error_from_auth` uses fixed messages only; `/me` and key lists
  never return digests. Presented API keys/proof tokens appear in a
  response body only as documented once-only issuance fields.
- **Cookie CSRF is layer-enforced.** Mounted routes set spine
  `csrf:false, session:false`; handlers call `enforce_cookie_csrf`
  after resolving the principal. Session-cookie principals get full
  double-submit + Origin/Sec-Fetch-Site (`419`); API-key/Bearer-JWT
  principals bypass cleanly. Pre-auth mutations use `enforce_origin`.
- **Blocking work off the reactor.** Every mounted route is
  `BodyPlan.Worker` via `auth_route_mask()`/`admin_route_mask()`
  (scoped-group merge: worker ORed on, csrf/session ANDed off).
- **Keys come from the app root.** `AuthEngine` keys inside
  `AuthWebConfig.engine`, `CsrfConfig.secret`, JWT verifier material:
  vault-named configuration only; obvious test literals only in tests.
  Never read a credential — hand secret reads to `system-admin`.
- **Explicit time.** `cfg.fixed_now > 0` pins auth time (tests);
  otherwise `Clock.wall()` seconds — never monotonic `Clock.now()`.

## Layout

| File | Contents |
|---|---|
| `src/guard.blood` | `AuthKind`, `AuthPrincipal`, `AuthWebConfig` (+ `now_unix`, `validate`, `api_key_max_ttl`), `CredentialInput`, `credentials_from_ctx`/`_checked` (+ `headers_all` scan), `principal_from_credentials`/`_ctx`/`optional_principal_from_ctx`, `AuthGuard`, `web_error_from_auth`, `bearer_is_api_key`, `check_tenant` |
| `src/middleware.blood` | `require_auth/role/any_role/permission/scope/tenant/mfa/admin` (+ `*_ctx`), `enforce_cookie_csrf`, `enforce_origin(ctx, cfg)`, cookie helpers (`auth_cookie_header`, `clear_auth_cookie_header`, `with_auth_cookie`, …) |
| `src/audit_bridge.blood` | `VaelxAuditBridge` (`new`/`from_traceparent`/`share`/`release`/`records`), `record_from_event`, `forward_event`/`forward_event_with`, `audit_outcome_of`, layer `VaelxAuditHook` |
| `src/routes.blood` | `mount_auth_routes`/`mount_admin_routes`, `dispatch_auth_route`/`dispatch_admin_route`/`dispatch_auth_web`, layer `AuthWebApp`, route-offset consts `RT_*`/`ADM_*` |
| `src/worker.blood` | `auth_route_mask`, `admin_route_mask`, `worker_config`, `new_auth_worker_pool`, `run_auth_worker_pool` (+ verified shareable-handler constraint notes) |
| `src/auth_web_tests.blood` | 29 zero-socket tests (see README) |

## Exact signatures (most-used)

```blood
pub enum AuthKind { ApiKey, BearerJwt, SessionCookie }
pub struct AuthPrincipal { kind, tenant_id, user_id, service_account_id,
    session_id, api_key_id, email, mfa_verified, roles, permissions }
pub struct AuthWebConfig { engine, jwt_verifier = .None, default_tenant_id = "",
    fixed_now = 0, cookie_name = "neotales_auth_session", cookie_path = "/",
    cookie_secure = true, cookie_strict = false, cookie_max_age_secs = .None,
    api_key_header = "X-API-Key", bearer_api_key_prefixes = [],
    expected_tenant_id = "", expected_issuer = "", expected_audience = "",
    jwt_expectations_required = false, trust_jwt_privilege_claims = false,
    api_key_allowed_scopes = [], api_key_max_ttl_secs = 0,
    csrf = CsrfConfig {}, expose_proof_tokens = false,
    auth_prefix = "/auth", admin_prefix = "/admin",
    auth_base_id = 1000, admin_base_id = 2000, mount_admin = true }
principal_from_credentials(input: CredentialInput, cfg) -> AuthPrincipal
    needs { neotales.auth.AuthStore, std.sys.Clock } fails { neotales.web.WebError }
principal_from_ctx(ctx: neotales.web.Ctx, cfg) -> AuthPrincipal   // same needs/fails
web_error_from_auth(e: neotales.auth.AuthError) -> neotales.web.WebError
require_role(p: AuthPrincipal, role: str) -> () fails { WebError }        // 403
require_mfa_ctx(ctx, cfg) -> AuthPrincipal needs { AuthStore, Clock } fails { WebError }
cfg.validate() -> () fails { WebError }                       // startup config gate (500)
enforce_cookie_csrf(ctx, cfg, p) -> () fails { WebError }   // session-kind only; 419
enforce_origin(ctx, cfg) -> () fails { WebError }           // canonical-origin aware; 419
credentials_from_ctx_checked(ctx, cfg) -> CredentialInput fails { WebError }
forward_event_with(bridge, event, otel, ip, user_agent) -> DispatchReport
mount_auth_routes(group: RouteGroup, mut router: WebRouter, cfg, base_id: u32) -> u32
dispatch_auth_route(mut ctx: Ctx, cfg, base_id: u32) -> Option<http.Response>
    needs { AuthStore, AuditHook, std.sys.Random, std.sys.Clock }
VaelxAuditHook(move bridge: VaelxAuditBridge): neotales.auth.AuditHook
    needs { neotales.db.Db, std.sys.Clock, std.sys.Random }
forward_event(bridge, event) -> neotales.audit.DispatchReport
    needs { neotales.db.Db, std.sys.Clock, std.sys.Random }
new_auth_worker_pool(workers: u64) -> http.WorkerPool
    needs { std.tasks.Tasks } fails { http.WorkerLimitExceeded }
```

## Wiring templates

Ready-made app (single mount):

```blood
provide { neotales.auth.web.AuthWebApp(cfg), neotales.web.AsExchange(web_cfg),
          neotales.web.SessionStore.Memory, neotales.web.EventSink.None,
          neotales.web.AuditEventHook.None,
          neotales.auth.DbAuthStore, neotales.auth.AuditHook.None,
          std.sys.Host } { neotales.web.serve_web(8080)? }
```

Relocatable multi-mount (`register`/`handle_ctx` in your `WebApp`):

```blood
fn register(mut router: neotales.web.WebRouter) {
    let g = neotales.web.RouteGroup.with_default_mask("/api/v1/auth")
    let _n: u32 = neotales.auth.web.mount_auth_routes(g, mut router, cfg, 200u32)
}
fn handle_ctx(mut ctx: neotales.web.Ctx) -> http.Response {
    match neotales.auth.web.dispatch_auth_route(mut ctx, cfg, 200u32) {
        .Some(r) => r,
        .None => neotales.web.unmatched_ctx_response(ctx),
    }
}
```

Audit bridge: build `AuditPipeline`, wrap with
`VaelxAuditBridge.from_traceparent(pipe, traceparent, tracestate, svc)`,
`defer bridge.release()`, provide `VaelxAuditHook(bridge.share())`
beside a `neotales.db.Db` layer; inspect via `bridge.records(0u64)`.

## Blood idioms that bite here

- `let` is mutable — never `let mut`. Read-borrow params by default:
  pass bare variables/fields, **not** `.clone()` (lint `needless_clone`
  is zero-tolerance in this package); clone only into owned results.
- Layer state holding a `Shared<...>` is linear: `defer release(move x)`
  in the layer body (see `VaelxAuditHook`, `AsExchange`).
- Closures are second-class: dispatch by route-id offset, never store
  handler closures in route tables.
- `ctx.query_u64` returns `Option<u64>` (fails `WebError`); `?` then
  `?? default`. `.find`/`.get` on JSON `Value` fail — wrap in `try`.
- Catch arms: name variants (`AuthError.NotFound => ...`); `_ => ?`
  re-fails inside `fails` fns (silent catches trip lint).
- Test clocks: `Clock.Fixed` wall is `0` — always pin
  `AuthWebConfig.fixed_now` in tests; use `Random.Live` (fixed random
  repeats token bytes).

## Anti-patterns

- Falling through precedence on present-but-invalid credentials.
- Spine-CSRF-only cookie protection on mounted routes (mask is off by
  design; `enforce_cookie_csrf` is the enforcement point).
- Returning digests/password hashes/raw tokens outside documented
  once-only issuance (`api_key`, gated proof `token` fields).
- `expose_proof_tokens: true` outside dev/tests.
- Running Argon2id/SQL on the reactor (unflagged routes) or claiming
  live worker dispatch works before services are shareable (see
  `worker.blood` constraint — live routes answer `501` fail-closed).
- Editing `lib/README.md` or root `AGENTS.md` for this package.

## Verification (must run, report exact output)

```sh
blood check
blood test lib/auth/web/
blood lint lib/auth/web/   # expect: ok: 0 lint findings
```

Commit on the task branch (never `main`/`master`; upstream default
is `dev`). Deferred: shareable `WorkerHandler` dispatch, OIDC flows
(`neotales.auth.oidc`), user enumeration port (`GET /users` is
lookup-or-self until `AuthStore` gains one), engine-owned MFA
session flags (`Session` has no `mfa_verified_at` yet — the web
layer derives session-level MFA from issue time vs factor
enablement), and per-request audit context inside engine-emitted
events (the hook seam carries no request context; handler-emitted
events use `forward_event_with` / explicit ip+user-agent).
