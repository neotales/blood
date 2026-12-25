# neotales.web

> [!WARNING]
> **Pre-alpha.** Blood, `pkg/http`, and its TLS/crypto are early pre-alpha
> and unaudited. Do not use `neotales.web` (or anything built on
> `pkg/http`'s crypto/TLS paths) in production. APIs will change.

A Blood-idiomatic web framework layer over `pkg/http`: typed errors
(RFC 9457 problems plus Microsoft REST API Guidelines error/collection/
long-running-operation primitives), configuration, a request context
with extractors, routing with route groups, sessions, CSRF protection, a
middleware spine, Inertia.js v1/v2, static assets, health/metrics
endpoints, and a resilient outbound client.

It deliberately has **zero** `neotales.db`, `neotales.crypto`,
`neotales.config`, and FFI dependencies. Database access stays behind
`neotales.db.Db` (provided by the app and called from handlers — ideally on
worker routes, see *Blocking work* below), configuration mapping happens
at the app root, and secrets are plain fields the app fills from wherever
it keeps them.

## Quickstart

Add the dependency (plus the root grants `blood pkg add http` prints —
in a workspace they belong in `workspace.blood`):

```blood
Package {
    name: "myapp"
    deps: [
        Dep { name: "neotales.web" }
        Dep { name: "http", source: .Blood, caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler] }
    ]
}
```

Blood has no imports: names are qualified (`neotales.web.WebApp`,
`http.Response`, …). Write the app as a `WebApp` layer; handlers dispatch
on route id in a `match` (Blood closures are second-class, so route ids
are the dispatch mechanism — the same idiom as `http.App`):

```blood
namespace app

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

Wire the spine and serve. `AsExchange` is the `http.Exchange` layer that
runs the whole middleware stack around your handlers:

```blood
pub fn main() fails { std.sys.IoError, http.RouteConflict, std.os.Errno } {
    provide { std.sys.Host, MyApp, neotales.web.AsExchange(cfg()), neotales.web.SessionStore.Memory, neotales.web.EventSink.None, neotales.web.AuditEventHook.None } {
        neotales.web.serve_web(8080)?
    }
}

fn cfg() -> neotales.web.WebConfig {
    neotales.web.WebConfig {
        csrf: neotales.web.CsrfConfig { secret: "REPLACE-ME from your secret store" },
        cookie_secret: "REPLACE-ME too",
        host_allowlist: ["example.com"],
    }
}
```

For tests, swap the host for fixed layers and drive `TestClient`
(zero sockets, see *Testing*).

## Architecture in one paragraph

Everything sits on `http.Exchange` (the monomorphic Rung-2 server seam):
`check_head` runs before the body is buffered, `handle` produces an
`Outcome`, and `on_send` is the single header choke point for every
response. `AsExchange` implements that spine. Middleware-resolved state
(request id, client IP, session, CSRF token, CSP nonce, principal) lives
in a `RequestExtras` snapshot keyed by `meta.request_id` in an
`ExtrasStore` that the spine evicts on `on_close`; handlers receive it
inside a typed `Ctx` together with the matched `http.Request`. Sessions
are loaded into the snapshot before dispatch and saved back (with a
fresh cookie) after the handler returns only when modified, created,
or rotated — untouched sessions are neither stored nor re-cookied, so
handlers mutate plain values without anonymous store growth.

## Routing and groups

`WebRouter` *records* `(method, path, id, MiddlewareMask)` rows; nothing
stores handler closures. At compile time the rows become an
`http.Router` (`BodyPlan.Worker` for worker routes, `body_limit` from the
mask). Two grouping styles:

- **Prefix stack** (mirrors `http.RouterBuilder`):
  `push_prefix` / `pop_prefix` / `set_flags` on one router.
- **Relocatable groups** (the `mount_auth(group)` style): a
  `RouteGroup` value (prefix + mask) passed to mount functions, which
  register through it, then mount anywhere:

```blood
fn mount_auth(group: neotales.web.RouteGroup, mut router: neotales.web.WebRouter) {
    group.post(mut router, "/sign-in", 10u32)
    group.post(mut router, "/sign-out", 11u32)
}
// caller: mount_auth(neotales.web.RouteGroup.new("/auth", mask), mut router)
```

Helpers: `resource(prefix, base_id, flags)` registers the six REST verbs
with consecutive ids; `mount(prefix, sub_router, flags)` grafts a
sub-router (masks merge: most flags AND, `worker`/`compress` OR,
`body_limit` keeps the tighter bound); `mount_api(prefix, contract,
base_id, flags)` registers a `@derive(http.Api)` contract's endpoints by
id (serve the derived typed client through
`http.Exchange.FromApp` outside `AsExchange` if you prefer generated
handlers — see AGENTS.md); `fallback(id)` routes unmatched `404`s to a
handler arm (typically SPA/static serving). `405`s are never masked by
the fallback; the default arm should return
`neotales.web.unmatched_ctx_response(ctx)` (correct `404`/`405` with
`Allow`).

Per-route switches are `MiddlewareMask` (`cors`, `csrf`, `session`,
`rate_limit`, `compress`, `security_headers`, `worker`, `body_limit`),
with `MiddlewareMask.default()` / `.api()` / `.none()` presets and
`with_worker` / `without_csrf` / … copiers.

## Middleware order

| # | Phase | Where | Behavior |
|---|---|---|---|
| 1 | Request ID + extras | `check_head` | Sanitize inbound `X-Request-Id` (visible ASCII, ≤128) or mint `req-<flight>-<counter>`; resolve client IP; per-request CSP nonce |
| 2 | Host allowlist | `check_head` | Mismatch → `421` problem, before any body is read |
| 3 | CORS preflight | `handle` | `http.cors_preflight` short-circuits `OPTIONS` |
| 4 | Rate limit | `handle` | GCRA check → `429` + `Retry-After` + `X-RateLimit-*` (before any session/CSRF/body work) |
| 5 | Session load | `handle` | Load/promote flash, or mint a fresh (unsaved) session shell |
| 6 | CSRF mint + check | `handle` | Mint/reuse double-submit token; verify mutations (matched routes only) |
| 7 | Dispatch | `handle` | `WebApp.handle_outcome` (Reply/Sse/Pull/Pipe/Upgrade) |
| 8 | Redirect rewrite | post | Inertia `301`/`302` → `303` after PUT/PATCH/DELETE |
| 9 | Compression | post | Gzip when gated in (see *Compression*) |
| 10 | Cookies | post | Session save + `Set-Cookie` only when modified/created/rotated (clearing cookie on `destroy_session()`), CSRF cookie |
| 11 | CORS headers | post | On every buffered response, errors included |
| 12 | Security headers + `X-Request-Id` | `on_send` | HSTS/CSP/nosniff/frame/referrer/permissions/COOP… (mask-gated) |
| 13 | Access log + metrics | post | `WebEvent.Access` to `EventSink` **and** `AuditEventHook`; counters |
| 14 | Extras eviction | `on_close` | Drop the `RequestExtras` entry |

Pure helpers for every step live in `mw_*.blood` and are usable from
hand-written `http.App`/`http.Exchange` layers without `AsExchange`
(see `docs/middleware-and-ctx.md`).

## Extractors (`Ctx`)

`param` / `param_u64` / `param_named` / `param_named_u64`, `query` /
`query_all` / `query_u64`, `json<T>()`, `form()` / `form_get`,
`header`, `bearer`, `cookie`, `signed_cookie`, `client_ip`,
`request_id`, `trace`, `session` / `set_session` / `session_get` /
`session_set` / `session_delete`, `csrf_token`, `flash_get` /
`flash_set`, `principal_id` / `set_principal`, `full_url`, `method`,
`path`, `target`, `route_id`, `match_status`. Failures are typed
`WebError`s (`BadRequest` for bad params/query, `BadJson` for bad
bodies — bodies are never echoed into error messages).

`session_mut` exists for parity with the plan but returns a *clone*
(Blood views cannot hand back a mutable session reference through this
API); prefer `session_get`/`session_set`, or mutate a `session()`
snapshot and call `set_session`.

## Errors and validation

Handlers `fail` with `WebError` from helpers; the edge converts with
`Reply.problem_default(err)` / `err.to_response(policy)`. Statuses:
`400` bad request / bad JSON, `401`, `403`, `404`, `405` (+`Allow`),
`409`, `413`, `419` CSRF, `421`, `422` validation, `429` (+`Retry-After`),
`500` internal. `http.ProblemPolicy.production()` is
`ProblemPolicy.Redact`, and `WebError` responses (JSON and HTML alike)
**always redact `detail` on every `5xx`, under both policies** — internal
messages are log-only and `IncludeDetails` cannot surface them here.
Never put secrets, paths, SQL, or driver text in client-visible fields.

`Validator` accumulates Laravel-style failures into `ValidationErrors`
(field → messages, optional Inertia error bag): `required`, `min_len`,
`max_len`, `email`, `url`, `range_i64`, `one_of`, `matches_prefix`,
`matches_suffix`. Non-`required` rules skip empty values. Finish with
`finish()` to inspect or `check()` to fail with
`WebError.Validation(errors)` (rendered as a `422` problem with an
`errors` extension member).

## Microsoft REST API responses

For JSON APIs, `src/rest.blood` implements the canonical REST design
(Microsoft REST API Guidelines + content-negotiated RFC 9457 + structured
response envelopes): a closed error-code set, one monomorphic error value
that renders as either `application/json` or
`application/problem+json`, success envelopes with a closed `meta`
registry, and long-running operations. The RFC 9457
`Reply.problem` / `Reply.problem_default` APIs above are unchanged and
remain the default for HTML-oriented stacks; pick one error shape per API
surface and stay consistent.

### Errors: one `ApiError`, two wire formats

`ApiErrorCode` is a closed enum of 16 codes. Each variant fixes its HTTP
status, wire token, and RFC 9457 problem title:

| Variant | Status | Wire `code` | Problem `title` |
|---|---|---|---|
| `BadRequest` | 400 | `"BadRequest"` | `"Bad request"` |
| `Unauthorized` | 401 | `"Unauthorized"` | `"Authentication required"` |
| `Forbidden` | 403 | `"Forbidden"` | `"Forbidden"` |
| `NotFound` | 404 | `"NotFound"` | `"Resource not found"` |
| `MethodNotAllowed` | 405 | `"MethodNotAllowed"` | `"Method not allowed"` |
| `Conflict` | 409 | `"Conflict"` | `"Conflict"` |
| `Gone` | 410 | `"Gone"` | `"Resource gone"` |
| `PreconditionFailed` | 412 | `"PreconditionFailed"` | `"Precondition failed"` |
| `RequestEntityTooLarge` | 413 | `"RequestEntityTooLarge"` | `"Request entity too large"` |
| `UnsupportedMediaType` | 415 | `"UnsupportedMediaType"` | `"Unsupported media type"` |
| `UnprocessableEntity` | 422 | `"UnprocessableEntity"` | `"Unprocessable entity"` |
| `PreconditionRequired` | 428 | `"PreconditionRequired"` | `"Precondition required"` |
| `TooManyRequests` | 429 | `"TooManyRequests"` | `"Too many requests"` |
| `InternalServerError` | 500 | `"InternalServerError"` | `"Internal server error"` |
| `NotImplemented` | 501 | `"NotImplemented"` | `"Not implemented"` |
| `ServiceUnavailable` | 503 | `"ServiceUnavailable"` | `"Service unavailable"` |

An `ApiError` carries the closed `code`, a stable machine-readable
`reason` (`area.specific`, e.g. `"resource.not_found"`), a safe `message`
(capped at 512 bytes on the wire), an optional `target`, up to 100
top-level `details` (`ApiErrorDetail`, recursive; `details` nesting
bounded to depth 2, `innererror` bounded to depth 3 counting the outer
`error` object — and never reset when recursing through `details` — with
a total budget of 200 serialized detail nodes per error),
an optional `docs` link, plus `activity_id` and an RFC 3339 `timestamp`.
The last two travel together as an `ApiTrace`
(`ApiTrace.new(activity_id, timestamp)`) — passed to `ApiError.new`,
`ApiError.from_web_error`, and `Reply.rest_error`, and turned into
success metadata with `ApiMeta.from_trace(trace)` — so adjacent string
arguments cannot be transposed.
`ApiErrorDetail.target` is always serialized (`null` when unset), while
its `details`/`innererror` are omitted when empty/`None`:

```blood
let err = neotales.web.ApiError.new(
    neotales.web.ApiErrorCode.NotFound,
    "resource.not_found",
    "No widget with that id.",
    neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
)
    .with_target("widget-9")
    .with_detail("InvalidField", "The widget field is required.", .Some("name"))
    .with_docs_base("https://api.example/errors")
neotales.web.Reply.api_error(err)
// 404 application/json + Vary: Accept + ActivityId: act-1
// {"error":{"code":"NotFound","reason":"resource.not_found",
//   "message":"No widget with that id.","target":"widget-9",
//   "details":[{"code":"InvalidField","message":"The widget field is required.","target":"name"}],
//   "innererror":null,"docs":"https://api.example/errors/resource.not_found",
//   "activityId":"act-1","timestamp":"2026-01-01T00:00:00Z"}}
```

`to_json_envelope()` always emits all nine `error` fields (no outer
`meta`). For every `5xx` code (`500`/`501`/`503`), the message is always
redacted to `"An internal server error occurred."` — on construction
and on serialization even if the field was mutated. For
`InternalServerError` (`500`) specifically, `target` is additionally
forced to `null`, `details` to `[]` (`errors` to `[]` in problem+json),
`innererror` to `null`, and `docs` to `null` (`type` to `null` in
problem+json) on serialization even if those fields were set via
builders or mutated; `with_docs_base` likewise keeps `docs` unset for
`500`.

Most handlers do not build `ApiError` by hand. `ApiError.from_web_error`
maps every `WebError` onto the closed codes (`BadRequest`/`BadJson` →
`400`, `Unauthorized` → `401`, `Forbidden`/`CsrfMismatch` → `403`,
`NotFound` → `404`, `MethodNotAllowed` → `405`, `Conflict` → `409`,
`PayloadTooLarge` → `413`, `Validation` → `422` with one `InvalidField`
detail per message (message `"One or more fields failed validation."`),
`TooManyRequests` → `429`, `MisdirectedRequest` → `400`, `Internal` →
a fully redacted `500`), and `Reply.rest_error` converts, negotiates,
and decorates in one call:

```blood
neotales.web.Reply.rest_error(
    neotales.web.WebError.Validation(bag),
    accept,                       // Option<str> from the Accept header
    "/api/v1/widgets",            // instance path (query stripped)
    neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
)
// 422, application/json or application/problem+json per negotiation,
// + Vary: Accept + ActivityId; Retry-After on 429, Allow on 405.
```

Negotiation (`negotiate_error_media_type`) returns
`application/problem+json` **only** when it is explicitly present with
`q > 0` and strictly higher quality than `application/json` (or
`application/json` is absent). `application/json`, `*/*`, a missing or
empty `Accept`, and `text/html` all stay `application/json`. The problem
document is derived from the same `ApiError` — `type` carries `docs`,
`title`/`status` come from the code, `detail` is the redacted/capped
message, `instance` has any `?query` stripped so it never leaks, and
`errors` is the details array. `Reply.api_error_negotiated(err, accept,
instance)` picks the format for a hand-built error.

### Success envelopes

`ApiResponse<T>` renders `{"data": ..., "meta": {...}}` (no `links`);
`ApiCollection<T>` renders `{"data": [...], "links": {...}, "meta":
{...}}`. `ApiMeta` is a closed registry: `activityId` and `timestamp`
always, plus optional `pageSize`, `hasMore`, `totalCount`, `warnings`
(omitted when empty), `preferenceApplied` (omitted when empty),
`rateLimit`, `replayed`, `pollAfterMs`, `durationMs`, `edition`, and
`schemaVersion` (warning `message`s are capped at 512 bytes on the
wire). `ApiLinks` always emits `self`, `next`, and `prev`
(`null` when unset), and `ApiCollection.new` auto-syncs `pageSize` /
`hasMore` from the data and `links.next` (`ApiCollection.to_json_str`
re-syncs them on a local meta copy, so post-construction mutation can
never desync `hasMore` and `links.next`):

```blood
let meta = neotales.web.ApiMeta.from_trace(
    neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
)
    .with_total_count(42u64)
let col = neotales.web.ApiCollection.new(
    items, // Vec<Widget>
    neotales.web.ApiLinks.new("/widgets").with_next("/widgets?$skiptoken=abc"),
    meta,
)
neotales.web.Reply.api_collection(col)
// 200 {"data":[...],
//      "links":{"self":"/widgets","next":"/widgets?$skiptoken=abc","prev":null},
//      "meta":{"activityId":"act-1","timestamp":"...","pageSize":<items.len()>,"hasMore":true,"totalCount":42}}
```

Lifecycle helpers cover the standard statuses:

- `Reply.api_ok(location, resp)` — `200` + `Location` + `ActivityId`.
- `Reply.api_created(location, resp)` — `201` + `Location` +
  `ActivityId`; the first two also send `Idempotency-Replayed:
  true|false` whenever `meta.replayed` is set.
- `Reply.api_collection(col)` — `200` + `ActivityId`.
- `Reply.api_accepted(operation_location, meta, retry_after_secs)` —
  `202` + `Location` + `ActivityId`, optional `Retry-After` and
  `Preference-Applied` (joined with `", "`); the body is
  `{"meta": {...}}` with `data` omitted.
- `Reply.api_no_content(activity_id)` — `204`, empty body, `ActivityId`.
- `Reply.api_not_modified(etag, activity_id)` — `304`, empty body,
  `ETag` + `ActivityId`.
- Fluent setters on any reply: `with_etag`, `with_retry_after`,
  `with_activity_id`, `with_location`.

### Long-running operations

`OperationStatus` is `Queued` / `Running` / `Succeeded` / `Failed` /
`Cancelled` (wire: lowercase; `is_terminal()` on the last three).
`OperationProgress.new(percent)` clamps to `0..=100` and adds optional
`phase`/`message`. `ApiOperation` carries `id`, `kind`, `status`,
optional `state_reason`, `created_at`, `started_at`, `finished_at`,
`expires_at`, `progress`, a raw-JSON `result_json` fragment (embedded
verbatim under the wire key `result`), an optional `error`, and its poll
`location`. Its JSON shape is monomorphic: every field is always
present, with unset optionals (`stateReason`, `startedAt`, `finishedAt`,
`expiresAt`, `progress`, `result`, `error`) serialized as `null`:

```blood
let op = neotales.web.ApiOperation.new(
    "op-1", "export", neotales.web.OperationStatus.Running,
    "2026-01-01T00:00:00Z", "https://api.example/operations/op-1",
)
    .with_progress(neotales.web.OperationProgress.new(40u8).with_phase("indexing"))
neotales.web.Reply.api_operation(op, meta)
// 200 + Location: <op.location> + ActivityId
// {"data":{"id":"op-1","kind":"export","status":"running","stateReason":null,
//   "createdAt":"...","startedAt":null,"finishedAt":null,"expiresAt":null,
//   "progress":{"percent":40,"phase":"indexing"},"result":null,"error":null,
//   "location":"..."},
//  "meta":{...}}
```

Start such work with `Reply.api_accepted` (`202`, `Location` at the
operation, `meta`-only body); poll `Reply.api_operation` until the
status is terminal.

## Sessions, flash, cookies

`SessionStore` service, three layers:

- `SessionStore.Memory` — in-process `SecureMap`, lost on restart.
  Bounded (`SESSION_MEMORY_MAX_ENTRIES`, 24 h sliding TTL via the
  provided clock) so anonymous floods cannot grow it without limit;
  `SessionStore.MemoryBounded(max_entries, ttl_secs)` tunes both.
- `SessionStore.SignedCookie(secret)` — self-contained signed payload
  (keyed BLAKE3). Not confidential, not revocable; rotating the secret
  invalidates everything. Saves stamp a server-side expiry (30 days
  default, `SessionStore.SignedCookieWithTtl(secret, ttl_secs)` to
  tune) checked on load, and refuse values over the 4 KiB browser
  cookie ceiling instead of silently vanishing.
- `SessionStore.Cache(cache.Config)` — `pkg/cache`-backed.

Data and flash maps are `std.SecureMap` (attacker-influenced keys).
Flash values set during request *N* are readable during *N+1* only
(`flash_get` reads the current bucket; `flash_set` queues into the next;
stores promote on load). The spine persists a session (and refreshes
the cookie) only when the handler modified it, created it by writing,
or rotated it — untouched anonymous shells are never stored. Log out
with `ctx.destroy_session()`: the stored id is forgotten, the clearing
cookie is emitted, and the old session cannot resurrect. Rotate on
privilege change: `session.rotated(new_id)` + `ctx.set_session(rotated)`
in your login handler (the spine destroys the old id when it sees the
rotation; `SessionStore.destroy(old_id)` explicitly also works —
exact recipe in `docs/middleware-and-ctx.md`).
Cookie attributes come from `SessionConfig.cookie`
(`http.CookieOptions`, `HttpOnly; Secure; SameSite=Lax; Path=/` defaults).

## CSRF

Double-submit, signed: token = 32 random bytes (hex); the cookie carries
`http.Cookie.sign(secret, token)`; forms/XHR must present the token in
`X-CSRF-TOKEN` / `X-XSRF-TOKEN` / `_token`, verified with
`std.crypto.ct_eq`. Set `CsrfConfig.secret` or every mutation fails
closed (`419`). `Origin` must match `Host` and
`Sec-Fetch-Site: cross-site` is always rejected (both gated by
`check_origin`/presence). Safe methods pass. The token cookie is
deliberately **not** HttpOnly (browser JS reads it); the mask flag
`csrf: false` exempts token-authenticated APIs that never rely on
cookies — never exempt browser routes.

## Security defaults

- **Errors:** `ProblemPolicy.Redact` (see above).
- **Host allowlist:** empty = any host; set `host_allowlist` in
  production (mismatch is `421` *before* the body is buffered).
- **Trusted proxies:** `ProxyConfig.trusted` (CIDR/exact rules). Empty
  trusts nobody and `X-Forwarded-For` is ignored. Caveat:
  `http.Exchange` exposes no peer address, so `client_ip()` walks the
  trusted chain from the right; entries left of the first untrusted hop
  are attacker-claimable — never ACL on them (see
  `docs/middleware-and-ctx.md`).
- **CORS:** fail-closed (empty `allow_origins` grants nothing);
  credentials require explicit origins (`"*"` is ignored then).
- **Headers:** HSTS, CSP (with optional per-request `{nonce}`), nosniff,
  frame options, referrer/permissions policies, COOP/COEP/CORP when set.
- **Compression (BREACH):** gzip is **off by default globally**. Enabling
  it via `CompressionConfig.enabled` on pages that reflect secrets
  (auth shells, CSRF tokens) creates a compression oracle — prefer the
  per-route `compress` mask opt-in on public bodies only. Gates: gzip
  accepted (no `q=0`), body ≥ `min_bytes`, compressible type, never
  `HEAD`/`204`/`304`/`1xx`/already-encoded/streaming outcomes;
  `Vary: Accept-Encoding` added on compression.

## Rate limiting

GCRA via `pkg/ratelimit` (`ShardedKeyedLimiter<str>`, per-second rate +
burst, optional `max_keys`). Denied → `429` problem +
`Retry-After` + `X-RateLimit-Limit`/`X-RateLimit-Remaining`. Bucket key
is the resolved client IP, or `RateLimitConfig.key_header`'s value when
set (that value is attacker-controlled unless your edge sets it — pair
with `max_keys`). A misconfigured limiter (invalid config at startup)
denies closed; validate with `ratelimit.KeyedConfig.validate` in `main`
to fail loudly instead. The limiter is keyed to `meta.start_ns`
(reactor turn time), which makes tests deterministic.

## Health, metrics, events

Mount the pure helpers as routes in your app:

- `healthz_response()` → `GET /healthz` = `200 {"status":"ok"}`
  (`application/json`, no I/O).
- `readyz_response(HealthChecks.check(), policy)` → `GET /readyz`:
  `200 {"status":"ready","checks":[...]}` (`application/json`) when all
  probes pass, else `503` `application/problem+json` (RFC 9457
  `type`/`title`/`status`/`detail` members) carrying the per-probe
  `checks` extension, with per-probe detail redacted under
  `ProblemPolicy.Redact`.
- `web_metrics.metrics_response(openmetrics)` → `GET /metrics`
  (Prometheus `0.0.4` or OpenMetrics 1.0.0 text). The spine records
  totals/5xx/429 into a `WebMetrics` set; hand layers can record their
  own statuses with `WebMetrics.record`.

`EventSink` (default `None`) receives `WebEvent.Access` /
`RateLimited` / `CsrfRejected` / `Error`; `EventSink.Memory` retains
them for tests. `AuditEventHook` is the separate none-by-default seam
for audit bridges (e.g. `neotales.audit`). Access records never carry
headers; `Authorization`/`Cookie` values are redacted by
`redact_header_value` when you add them yourself. `AccessLogWrap` is a
standalone Exchange wrapper for hand-written stacks.

## Inertia.js v1/v2

Full protocol in `src/inertia.blood` (guide: `docs/inertia.md`):

- `InertiaRequest.from_ctx(ctx)` parses `X-Inertia`, version, partial
  `only`/`except`, `X-Inertia-Reset`, error bag.
- `InertiaPage` builders: `prop` / `prop_json`, `always`, `optional`,
  `defer`/`defer_json` (v2 groups), `merge` / `deep_merge`,
  `with_errors(errors, bag)`, `with_shared`, `with_status`,
  `encrypt_history` / `clear_history`.
- `respond_ctx(ctx, cfg, page)`: `409` + `X-Inertia-Location` on GET
  version mismatch; JSON page object for Inertia visits; escaped
  HTML root shell (`http.HtmlBuf`, `data-page`) on initial loads;
  `Vary: X-Inertia` merged without clobbering `Vary: Origin`.
- `location_ctx(ctx, url)` hard redirects; `303` rewrites after
  PUT/PATCH/DELETE are applied by the spine automatically.
- `AssertablePage` parses responses in tests (component, props,
  deferred groups, merge lists, bagged error messages).

Inertia handlers should still compute props **lazily** on partial
reloads: `wants_prop(ireq, component, key)` for normal props, and the
kind-aware `wants_optional(ireq, component, key)` /
`wants_deferred(ireq, component, group, key)` for optional/deferred
props (both `false` on full loads, where those kinds are never sent) —
Blood has no boxed lazy closures in props, by design.

## Static assets and SPA fallback

`StaticAssets` is an in-memory map (`add_text` / `add_bytes` /
`from_dir(root, prefix)` behind `std.sys.Fs` at the app root) with
content-derived ETags, `Cache-Control`, extension MIME types, and
`If-None-Match` → `304`. `serve` refuses unsafe paths (dot segments,
backslashes, empty interior segments) instead of normalizing.
`with_spa_fallback("/index.html")` serves the index for extensionless
misses only (missing `*.js`/`*.png` stay `404`). Wire it as the
fallback route (id from `WebRouter.fallback`) or from the `AsApp`
adapter.

## Blocking work (workers)

Blood's HTTP reactor is single-threaded and non-suspending: Argon2id
(50–200 ms) or synchronous DB calls inside `handle` stall every open
connection. Mark such routes `MiddlewareMask { worker: true }`
(`BodyPlan.Worker`): production dispatches them onto
`http.WorkerPool` (provide `http.WorkerLane.FromPool(pool)` from
`pkg/http`); under single-shot test dispatch they run **inline**;
under a live reactor with `WorkerHandler.None` they answer `501`.
See `docs/testing-and-workers.md`.

## Resilient outbound client

`ResilientHttpClient` wraps `http.Client` with a circuit breaker and
bulkhead (`neotales.resilience`), bounded retries with exponential
backoff and `Retry-After` honoring capped by config
(`neotales.retry` pacing), returning `http.ClientResponse` or
`ResilientError.{CircuitOpen,BulkheadFull,Client,InvalidConfig}`.
Retries are restricted to idempotent methods by default (an
`Idempotency-Key` header opts a single request in),
and `execute` blocks on backoff sleeps — run it on a worker lane.
Build one per downstream host at the app root; stub `http.Client` in
tests (`http.Client.Stub` + `ClientStubCtrl.on_get`, zero sockets).

## Testing

Everything is testable without sockets: `TestClient` (wraps
`http.TestServer`) or `http.call_exchange`, fixed
`std.sys.Clock.Fixed` / `std.sys.Random.Fixed`, `SessionStore.Memory`,
`EventSink.Memory`, and `http.Client.Stub` for outbound calls. The
package's own `src/web_tests.blood` (51 tests, plus the 28-test Microsoft
REST suite in `src/rest_tests.blood`) is the reference —
including cookie extraction across calls (headers are not auto-carried)
and the Inertia assertion matrix. Patterns:
`docs/testing-and-workers.md`.

## Configuration

`WebConfig` is a plain struct (no env/file/vault reads). Build it with a
literal at the app root, or decode pairs with `WebConfig.from_pairs`
(keys: `host`, `body_limit`, `session.*`, `csrf.*`, `compression.*`,
`proxy.trusted`, `cors.*`, `security.*`, `rate.*`, `cookie.secret`,
`problem_policy`). App-root recipe for mapping `neotales.config` (or any
snapshot) onto pairs: `docs/middleware-and-ctx.md` + AGENTS.md.

## Limitations (v1, honest)

- `Ctx` owns a **clone** of the dispatched `http.Request` (the Exchange
  spine borrows the original). Correct, but bodies are copied per
  request.
- `Ctx.client_ip()` has no transport peer (see *Trusted proxies*).
- `Ctx.session_mut()` returns a clone snapshot (see *Extractors*).
- `AsApp` is a routing-only adapter — no spine middleware (no sessions,
  CSRF, rate limiting, cookie writes). Use `AsExchange` for anything
  user-facing.
- SSE/Pull/Pipe need `handle_outcome` overrides and live lanes
  (`SseHub`, `PipeLane`); single-shot test dispatch truncates streams.

## Gates

```sh
blood check
blood test lib/web/
blood lint   # no findings under lib/web/
```
