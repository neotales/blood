# Recipes

`neotales.auth.web` joins `neotales.auth` (engine, store, JWT verifier),
`neotales.web` (routing, CSRF, cookies) and `neotales.audit` (the
`VaelxAuditHook` bridge). All names below are from
`lib/auth/web/src/` (`blood map --sig --in lib/auth/web`).

## Mount the auth routes

```blood
let config = neotales.auth.web.AuthWebConfig {
    engine: neotales.auth.AuthEngine.new(digest_key, mfa_key, "mfa-key-2026-01"),
    csrf: neotales.web.CsrfConfig { secret: csrf_secret },
    cookie_secure: true,
}
provide {
    std.sys.Host,
    neotales.auth.web.AuthWebApp(config),
    neotales.web.AsExchange(web_config),
    neotales.web.SessionStore.Memory,
    neotales.web.EventSink.None,
    neotales.web.AuditEventHook.None,
    neotales.auth.DbAuthStore,
    neotales.auth.AuditHook.None
} {
    neotales.web.serve_web(8080)?
}
```

`AuthWebConfig` fields beyond the ones shown: `jwt_verifier: Option<JwtVerifier>`
(none rejects every JWT-shaped bearer token, fail closed),
`default_tenant_id` (`""` means the request body must carry `tenant_id`),
`fixed_now` (pinned clock for tests, `0` reads the wall clock),
`cookie_name`, `cookie_path`, `cookie_strict`, `cookie_max_age_secs`,
`api_key_header` (default `X-API-Key`) and the bearer-prefix rules.
Call `cfg.validate()?` at startup; it fails with `WebError` on bad config.

Mounted paths under your chosen prefix: `POST /register`,
`POST /sign-in`, `GET /me`, rotation and sign-out routes, MFA enrol and
verify routes, magic-link, verify-email and reset-password routes, and
`POST`, `GET`, `DELETE /api-keys` (create, list, revoke). Route-id
constants `RT_SIGN_IN` and friends are offsets inside one mount; admin
mounts add `ADM_USERS`, `ADM_INVITATIONS`, `ADM_INVITATION_ACCEPT`,
`ADM_ROLES_ASSIGN` and `ADM_AUDIT` (`ADMIN_ROUTE_COUNT`).

To mount by hand instead of `AuthWebApp`, register a `RouteGroup` and call
`mount_auth_routes(group, mut router, cfg, base_id)` (and
`mount_admin_routes(...)` for admin), then dispatch with
`dispatch_auth_route(mut ctx, cfg, base_id)` in `handle_ctx`. Two mounts
in one app need distinct id bases.

## Resolve the principal in a handler

Credential precedence: API key header first, then Bearer, then the session
cookie. A Bearer value starting with a configured key prefix is treated as
an API key before the JWT shape test.

```blood
let cfg: neotales.auth.web.AuthWebConfig = my_config
let principal = neotales.auth.web.principal_from_ctx(ctx, cfg)?
assert principal.is_user()
assert principal.has_role("admin")
```

One-shot helpers that resolve and check in one call:
`require_auth_ctx(ctx, cfg)`, `require_admin_ctx(ctx, cfg)`,
`require_mfa_ctx(ctx, cfg)`, `require_scope_ctx(ctx, cfg, "reports:read")`,
`require_permission_ctx(ctx, cfg, perm)`, `require_role_ctx(ctx, cfg, role)`,
`require_tenant_ctx(ctx, cfg, tenant_id)` and `require_any_role_ctx`.
`optional_principal_from_ctx(ctx, cfg)` returns `.None` for anonymous
requests instead of failing.

## Check a principal you already resolved

```blood
pub fn check(principal: neotales.auth.web.AuthPrincipal) fails { neotales.auth.web.AuthError } {
    neotales.auth.web.require_scope(principal, "reports:read")?
}
```

The pure checkers take the principal directly: `require_auth(p)`,
`require_admin(p)` (API-key principals never pass admin: keys carry
scopes, not roles), `require_mfa(p)`, `require_scope(p, scope)`,
`require_permission(p, perm)`, `require_role(p, role)`,
`require_any_role(p, roles)`, `require_tenant(p, tenant_id)`. They fail
with `neotales.web.WebError` (`401`, `403` or tenant mismatch).

## Cookie CSRF rules

Cookie-authenticated mutating requests must pass `enforce_cookie_csrf(ctx,
cfg, principal)` or `enforce_origin(ctx, cfg)`. API-key and Bearer
principals are exempt: they do not ride cookies, so a cross-site form
cannot attach them. The `auth_route_mask()` and `admin_route_mask()`
helpers mark auth and admin routes as worker routes (blocking password
work) with CSRF applied.

Set and clear the session cookie on replies:

```blood
let reply = neotales.auth.web.with_auth_cookie(reply, cfg, raw_session_token)
let cleared = neotales.auth.web.with_cleared_auth_cookie(reply, cfg)
```

`auth_cookie_options(cfg)` and `auth_cookie_header(cfg, token)` are the
lower-level forms.

## Bridge auth audits into the audit pipeline

```blood
let bridge = neotales.auth.web.VaelxAuditBridge.new(pipeline, otel_context)
provide { neotales.auth.web.VaelxAuditHook(bridge.share()) } {
    // AuthEngine audit events now land in the AuditPipeline.
}
```

`forward_event(bridge, event)` and `forward_event_with(bridge, event,
otel, ip, user_agent)` map one `AuditHookEvent` by hand;
`record_from_event(event, otel)` is the pure mapping.
`VaelxAuditBridge.from_traceparent(pipe, traceparent, tracestate,
service_name)` seeds the bridge from W3C trace headers.
`audit_outcome_of(outcome_str)` maps outcome strings to
`neotales.audit.AuditOutcome`.
