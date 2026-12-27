# Recipes and capability notes

Existing guides in this folder cover specialised topics and stay the
reference for them: [Inertia protocol](inertia.md), [middleware and Ctx](middleware-and-ctx.md),
and [testing and workers](testing-and-workers.md). This page collects
short, pasteable recipes for the everyday surface. Every name below is in
`lib/web/src/` (checked with `blood map --sig --in lib/web`).

## Capability summary

| Area | Entry points |
| --- | --- |
| App wiring | `WebApp` layer, `AsExchange(cfg)`, `AsApp`, `serve_web(port)` |
| Routing | `WebRouter.new()`, `get`, `post`, `put`, `patch`, `delete`, `any`, `add`, `add_with_flags`, `mount`, `RouteGroup.new(prefix, flags)`, `resource(base_id, flags)` |
| Request context | `Ctx` extractors: `param_named_u64`, `query_u64`, `json<T>()`, `form_get`, `bearer`, `cookie`, `signed_cookie`, `session_get`, `flash_get` |
| Replies | `Reply.text`, `json`, `html`, `bytes`, `download`, `redirect`, `see_other`, `no_content`, `problem_default`, `api_ok`, `api_created`, `api_accepted`, `api_collection`, `api_operation`, `rest_error` |
| Errors and validation | `WebError` constructors, `ValidationErrors.new().add(...)`, `Validator.new()` checks, `Reply.rest_error(...)` |
| Sessions and CSRF | `SessionStore.Memory`, `SessionStore.SignedCookie(secret)`, `SessionStore.Cache(cfg)`, `CsrfConfig { secret }`, `csrf_check(...)` |
| Middleware helpers | `apply_security_headers`, `apply_cors`, `apply_compression`, `AccessLogWrap`, `host_allowed`, `TrustedProxySet`, `default_rate_limiter` |
| Static assets and health | `StaticAssets.new()`, `add_text`, `from_dir`, `healthz_response()`, `readyz_response(...)`, `WebMetrics.new()` |
| Outbound resilience | `ResilientHttpClient.new(cfg)`, `execute(req)`, `breaker_state`, `reset_breaker` |
| Testing | `TestClient.new()`, `TestClient.get`, `post_json<T>()` |

Not supported in this package: there is no database layer, no template
engine beyond `html.Html` values passed to `Reply.html`, and no built-in
auth engine. Mount `neotales.auth.web` for sign-in routes and
`neotales.audit.web` for audit events. WebConfig secrets stay at the app
root: `neotales.config.web` exists so pure web consumers do not pull the
config and vault capability set.

## Register routes and answer with Reply

Blood has no imports, so names carry the `neotales.web.` prefix. Handlers
dispatch on the route id passed to `register`.

```blood
layer MyApp: neotales.web.WebApp {
    fn register(mut router: neotales.web.WebRouter) {
        router.get("/", 0u32)
        router.get("/users/{id}", 1u32)
        router.post("/users", 2u32)
    }

    fn handle_ctx(mut ctx: neotales.web.Ctx) -> http.Response {
        match ctx.route_id() {
            0u32 => neotales.web.Reply.text(200u16, "home").into_response(),
            1u32 => {
                match (try ctx.param_named_u64("id")) {
                    .Ok(id) => neotales.web.Reply.text(200u16, "user ${id}").into_response(),
                    .Err(err) => neotales.web.Reply.problem_default(err).into_response(),
                }
            },
            2u32 => neotales.web.Reply.text(201u16, "created").into_response(),
            _ => neotales.web.unmatched_ctx_response(ctx),
        }
    }
}
```

## Build a router and a route group without serving

```blood
let router = neotales.web.WebRouter.new()
router.get("/healthz", 0u32)
let group = neotales.web.RouteGroup.new("/api/v1", neotales.web.MiddlewareMask.api())
group.get(mut router, "/widgets/{id}", 1u32)
let ids = neotales.web.RouteIds.new(100u32)
assert ids.next_id() == 100u32
assert router.len() == 2u64
```

`MiddlewareMask.api()` and `MiddlewareMask.default()` presets exist, plus
`.with_worker()`, `.with_compress()`, `.with_body_limit(limit)` and
`.without_csrf()` modifiers. `WebRouter.compile()` folds the router into
an `http.Router` and fails with `http.RouteConflict` on overlapping routes.

## Validate input

```blood
let v = neotales.web.Validator.new()
v.required("name", .Some(name))
v.min_len("name", name, 2u64)
v.email("email", email)
v.range_i64("port", port, 1i64, 65535i64)
let errors: neotales.web.ValidationErrors = v.finish()
assert errors.is_empty()
```

`Validator` also has `max_len`, `url`, `one_of`, `matches_prefix` and
`matches_suffix`. `ValidationErrors.add(field, message)` builds the same
bag by hand. Send the bag back with `Reply.rest_error(WebError.Validation(bag), ...)`.

## Serve static text and assets

```blood
let assets = neotales.web.StaticAssets.new()
assets.add_text("/robots.txt", "User-agent: *\n", "text/plain")
let resp: Option<http.Response> = assets.serve("/robots.txt", .None)
assert resp.is_some()
assert neotales.web.etag_for(std.bytes.of_str("x")).starts_with("\"")
```

`StaticAssets.from_dir(root, url_prefix)` loads a directory with depth,
file-count and total-bytes caps (`STATIC_FROM_DIR_*` constants) and fails
with `std.sys.IoError`. `with_spa_fallback(index_path)` and
`serve_or_spa` cover single-page app shells.

## Health, metrics and resilient outbound calls

```blood
assert neotales.web.healthz_response().status == 200u16
let ready = neotales.web.readyz_response(
    [neotales.web.ProbeResult.ok("db")], http.ProblemPolicy.Redact)
assert ready.status == 200u16
let metrics = neotales.web.WebMetrics.new()
metrics.record(404u16)
assert metrics.requests_total() == 1u64
assert metrics.errors_total() == 1u64
```

```blood
let cfg = neotales.web.ResilientConfig {}
let client = neotales.web.ResilientHttpClient.new(cfg)?
let state = client.breaker_state()
client.reset_breaker()
```

`ResilientHttpClient.execute(req)` retries idempotent methods only when
the status or error is retryable (`is_retryable_status`,
`is_idempotent_method`, `resilient_retryable`) and respects breaker and
bulkhead limits from `ResilientConfig`.

## Test with TestClient

Provide `AsExchange`, a session store and the event sinks, then dispatch
in memory. Cookies are not carried between calls: extract `Set-Cookie`
headers and replay them yourself. Full details: [testing and workers](testing-and-workers.md).

```blood
provide { MyApp, neotales.web.AsExchange(web_cfg), neotales.web.SessionStore.Memory, neotales.web.EventSink.None, neotales.web.AuditEventHook.None, std.sys.Random, std.sys.Clock } {
    let client = neotales.web.TestClient.new()?
    let res = client.get("/users/7")
    assert res.status == 200u16
}
```
