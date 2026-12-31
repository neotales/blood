# neotales.auth.web

Connects `neotales.auth` authentication services to `neotales.web` routes and CSRF checks.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/auth/web --name neotales.auth.web
```

Blood, its crypto, `pkg/http`, and `pkg/jwt` are pre-alpha and unaudited. Do not use this package with production secrets.

## What you can do 🔐

**Mount authentication routes.** Supply the auth and web layers with secrets obtained from your secret store. Mounted handlers mark blocking work as worker work.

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
    neotales.auth.AuditHook.None,
    crypto.Unaudited
} {
    neotales.web.serve_web(8080)?
}
```

**Guard a principal.** API-key principals carry their key scopes and `require_admin` denies them.

```blood
pub fn check_scope(principal: neotales.auth.web.AuthPrincipal) fails { neotales.web.WebError } {
    neotales.auth.web.require_scope(principal, "reports:read")?
}
```


**Resolve and check in one call.** 🔐 Cookie, Bearer and API-key credentials resolve in a fixed precedence order. API-key principals carry scopes and never pass `require_admin`.

```blood
let principal = neotales.auth.web.require_scope_ctx(ctx, cfg, "reports:read")?
assert principal.has_permission("reports:read")
```

Docs: [recipes](docs/recipes.md) covers mounting, route masks, cookie CSRF and the audit bridge. [Reference](docs/reference.md) lists every route offset constant and the not yet supported list (no OIDC routes here: use `neotales.auth.oidc`).

## Licence

[MIT](../../../LICENSE.md)
