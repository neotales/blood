# neotales.audit.web

The HTTP seam joining [`neotales.audit`](../../audit/README.md) (the
`AuditPipeline`, privacy policy, queryable sinks) and
[`neotales.web`](../../web/README.md) (the `AuditEventHook` /
`EventSink` event seams, `Ctx`, routing, the `AsExchange` spine): web
security and access events become audit records through your
pipeline, handlers can stamp request context onto records with one
helper call, and a tenant-scoped `GET /audit` endpoint serves the
recorded history as JSON.

> **⚠ Pre-alpha.** Blood (`anomalyco/blood`) and `pkg/http` are
> pre-alpha and unaudited — **do not use this package for production
> traffic yet**. Suitable for feature parity, loopback testing, and
> staging pilots behind a production cutover gate.

## Design

- **One seam, two stable neighbours.** `neotales.audit` keeps zero
  `http` surface and `neotales.web` keeps zero audit surface; this
  package is the only place they meet. Deps: `neotales.audit`,
  `neotales.web`, `neotales.uuid`, `http` (`.Blood`).
- **The pipeline stays authoritative.** Every forwarded record goes
  through `AuditPipeline.emit`, so enrichment, the final
  `PrivacyPolicy` pass, validation, and the hash chain apply exactly
  as they do for non-HTTP emitters. This package only *maps* events
  to records and *reads* pages back.
- **Security events always, access events opt-in.** `http.rate_limited`,
  `http.csrf_rejected`, and `http.error` are recorded by default.
  `http.request` access records require
  `AuditWebConfig.emit_access_events: true` and skip
  `skip_paths` (default `/healthz`, `/readyz`, `/metrics`).
- **Fail closed on scope.** The list endpoint forces the caller's
  tenant: a `tenant_id` query naming any other tenant is a `403`,
  never a silent widening. Errors carry fixed messages only.

## Event mapping

`record_from_web_event(event, cfg)` is the pure mapping (also what
the hook layers use); `forward_web_event(bridge, event)` additionally
emits through the bridged pipeline.

| Web event | Audit name | Outcome | Fields / dimensions |
|---|---|---|---|
| `RateLimited { key, retry_after_secs }` | `http.rate_limited` | `Denied` | dimensions `key` (sanitized, see Privacy), `retry_after_secs` |
| `CsrfRejected { method, path }` | `http.csrf_rejected` | `Denied` | dimensions `method`, `path` |
| `Error { status, message }` | `http.error` | `Error` for 5xx, `Denied` for 4xx (incl. 401/403) | dimension `status`; `message` is **not** copied (it may carry unredacted detail) |
| `Access(rec)` (opt-in, not skipped) | `http.request` | by status (5xx `Error`, 4xx `Denied`, else `Ok`) | `ip` from `client_ip` (absent when `"unknown"`), principal (below), W3C trace in `otel`; metadata + dimensions carry `method`, `path`, `status`, plus `request_id`/`duration_ms` in metadata |

Record IDs/timestamps are fresh on every forwarded event
(UUIDv7 at the wall clock; needs `std.sys.Clock` +
`std.sys.Random` — provide the live layers in production, not the
fixed test layers, or IDs repeat).

### Privacy

The pipeline privacy pass governs the `user_name`/`ip` fields. Two
values would otherwise bypass it, so the bridge handles them itself:

- **Email-shaped principals** (`principal_id` containing `@`) land in
  `user_name` — masked/dropped by the pipeline policy — never in the
  never-masked `user_id` column. Opaque principal IDs stay in
  `user_id` verbatim.
- **Rate-limit keys** land in dimensions, which the pipeline does not
  scrub. An IPv4 key is formatted per the config IP mode (`/24` under
  `Subnet`, `[redacted]` under `Omitted`); an email-shaped key is
  masked as an email — even under `PiiLogMode.Full`, dimension keys
  are never recorded verbatim. Keep `AuditWebConfig.privacy` in step
  with the pipeline's policy: its default is fail-safe
  (`Masked`/`Subnet`) because the bridge cannot read the pipeline's
  policy back, so a *stricter* pipeline policy (for example
  `ip_mode: .Omitted`) must be mirrored here explicitly or a
  rate-limit IP key would land in dimensions at `/24` granularity.

### Bounded request fields (no silent suppression)

Every request-controlled value is bounded/sanitized before it is
stamped onto a record, on a UTF-8 codepoint boundary: `User-Agent`
and `tracestate` to 2048 B (CR/LF/NUL stripped from `tracestate`),
`client_ip` to a parseable IP/`/24`/`/48` network or absent (an
untrusted `X-Forwarded-For` hop is otherwise echoed verbatim),
principal to 128 B (`user_id`) / 320 B (`user_name`), and `path` to
2048 B wherever it lands in metadata/dimensions. Without this, one
oversized header would make `AuditRecord.validate()` reject the
whole record — and the hook layers, which cannot fail the request
they observe, would silently drop it. Numeric dimensions
(`retry_after_secs`, `duration_ms`, `status`) encode as unsigned
(`std.json.Value.from_u64`), never wrapped negative above
`i64::MAX`.

## Quickstart

```blood
// App root shape: build the pipeline once, bridge it, provide the
// two hook layers in place of the None defaults.
let db_sink = neotales.audit.DbAuditSink.new("vaelx_audit")?
// (apply AuditMigrationSpec.module() through a MigrationRunner first —
//  the sink never runs DDL. See neotales.audit README.)
let pipe = neotales.audit.AuditPipeline.new(
    Option.None,
    [neotales.audit.Sink.db_of(db_sink)],
    [],
    neotales.audit.PipelineConfig.new().with_privacy(
        neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet)),
)?
let cfg = neotales.audit.web.AuditWebConfig {
    service_name: "my-service",
    emit_access_events: false,   // security events only
    privacy: neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet),
}
let bridge = neotales.audit.web.WebAuditBridge.new(pipe, cfg)
defer bridge.release()

provide { std.sys.Host,
          MyApp,
          neotales.web.AsExchange(web_cfg),
          neotales.web.SessionStore.Memory,
          neotales.audit.web.WebAuditEventSink(bridge.share()),
          neotales.audit.web.WebAuditHook(bridge.share()),
          neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()),
          std.sys.Random.Live, std.sys.Clock.Live } {
    neotales.web.serve_web(8080)?
}
```

Why two layers? The `AsExchange` spine delivers `CsrfRejected` and
`Access` to `AuditEventHook`, but spine-generated `RateLimited` and
`Error` events (rate-limit rejections, host-allowlist `421`s) go only
to `EventSink`. `WebAuditHook` covers the hook seam;
`WebAuditEventSink` forwards exactly the sink-only variants and drops
`Access`/`CsrfRejected` so nothing is recorded twice. Contract:
while `WebAuditEventSink` is provided, do **not** hand-emit
`RateLimited`/`Error` with `neotales.web.emit_event` (both seams
would record them) — use `record_http_audit` for handler-level
events. Hand-written layers that only use `emit_event` need just
`WebAuditHook`.

> **⚠ Synchronous sinks block the reactor.** Both layers run
> `AuditPipeline.emit` **synchronously under the bridge mutex on the
> calling thread** — in an `AsExchange` spine that is the reactor
> thread (`check_head`/`handle`). A synchronous `DbAuditSink` (the
> Quickstart shape above) therefore performs SQL `INSERT` I/O inline
> during request handling and serializes concurrent requests behind
> database latency; the `worker: true` guidance for `GET /audit`
> does not cover this write path. For live reactors, put a
> `BufferedSink` in the pipeline and drain it off-reactor (a worker
> lane or shutdown hook) through the bridge passthroughs below.

The bridge forwards the pipeline lifecycle the handle otherwise
traps: `bridge.flush()` and `bridge.shutdown()` drain buffered
queues (returning `FlushReport` totals), `bridge.chain_state()`
inspects a `HashChainSink`, `bridge.reconcile_chain(head_hash,
confirmed_count)` reconciles a halted chain, and
`bridge.buffered_failures()` / `bridge.buffered_waits_ms()` expose
poison pills and recorded retry waits. Call `flush()`/`shutdown()`
on your drain/shutdown path so buffered records are never stranded
in the bridged pipeline.

## Handler helper: `record_http_audit`

```blood
// Inside a WebApp handler, after auth sets the principal:
let report = neotales.audit.web.record_http_audit(
    bridge, ctx, "billing.invoice.exported", .Ok,
    Option.Some("{\"invoice_id\":\"inv-1\"}"))
// Tenant-scoped variant: record_http_audit_in_tenant(bridge, ctx, tenant, ...)
```

The helper stamps, then emits through the pipeline (so privacy still
applies after stamping): `principal_id` from `Ctx`, `client_ip`
(absent when the spine resolved `"unknown"` — note the spine trusts
`X-Forwarded-For` only behind configured trusted proxies),
`User-Agent`, the W3C trace (`Ctx.trace()`, falling back to parsing
the inbound `traceparent` header), and `request_id`/`method`/`path`
into metadata (unless your `metadata_json` already carries them).
Malformed caller metadata falls back to an empty object plus those
auto keys — a logging helper never fails the handler it observes.
The return value is the pipeline `DispatchReport`; check
`report.is_ok()` in tests/diagnostics.

## The `GET /audit` endpoint

Mount it anywhere and dispatch by route id (the `WebApp` idiom):

```blood
fn register(mut router: neotales.web.WebRouter) {
    let ids = neotales.audit.web.mount_audit_routes_at(
        mut router, "/audit", true, 100u32)   // worker: SQL off the reactor
}
fn handle_ctx(mut ctx: neotales.web.Ctx) -> http.Response {
    match neotales.audit.web.dispatch_audit_route(
        mut ctx, cfg, ids, Option.Some(principal_tenant), db_sink) {
        .Some(r) => r,
        .None => neotales.web.unmatched_ctx_response(ctx),
    }
}
```

`mount_audit_routes(mut router, prefix, worker)` allocates the id at
`router.len()` and returns `(router, AuditRouteIds)`;
`mount_audit_routes_at(..., base_id)` is the explicit-range form
(matching `neotales.auth.web` mounts). The route mask is worker
dispatch on (when `worker`), spine session/CSRF off. **The handler
performs no authentication of its own** — mount it behind your auth
guard and pass the caller's tenant as `forced_tenant`. Loopback test
dispatch runs worker routes inline; a live reactor needs a worker
lane (see `neotales.web` worker docs) or answers `501` fail-closed.

Query parameters (`parse_audit_query`):

| Key | Meaning |
|---|---|
| `tenant_id` | exact tenant filter; must equal `forced_tenant` when forced (`403` otherwise) |
| `user_id`, `name` | exact-match filters |
| `outcome` | `ok` / `denied` / `error`, any case (anything else: `400`) |
| `since`, `until` | Unix seconds; values above `10^12` are taken as nanoseconds. `since` inclusive, `until` exclusive; inverted or malformed: `400`. Aliases: `since_unix`, `until_unix` (both spellings are validated when present; the primary wins) |
| `limit` | page size, clamped to `1..=max_page_limit` (default `50`, max `200`, audit ceiling `1000`). One page is assembled in memory, so size `max_page_limit` for your concurrent worker threads (`1000` records can mean ~64 MiB of JSON) |
| `cursor` | previous page's last record ID (from `next_cursor`); unknown cursors are `400`, never a silent restart |

Response `200 application/json`:
`{"items":[<record>…],"total":N,"limit":N,"next_cursor":<id|null>}`,
newest-first. Each item carries `id`, `name`, `outcome`,
`timestamp_unix_ns`, `tenant_id`, `user_id`, `user_name`, `ip`,
`user_agent`, `node`, the W3C fields, and `metadata`/`dimensions` as
embedded canonical JSON. Failures are redacted RFC 9457 problems
(`400` invalid query, `403` tenant mismatch, `500` store failure)
with fixed messages. Error responses carry `Cache-Control: no-store`
like the `200` path. Blank query values (`?since=`, `?limit=`, …)
count as absent for every key.

Two handler forms exist: `handle_audit_list` over a
`neotales.audit.DbAuditSink` (production) and
`handle_audit_list_sink` over a tagged `neotales.audit.Sink`
(memory sinks in tests). `dispatch_audit_route` /
`dispatch_audit_route_sink` are the route-id dispatchers.

## Configuration

`AuditWebConfig` is a plain value (`new()`, struct literal, or the
`with_*` builders). `AuditWebConfig.from_pairs(pairs)` decodes flat
key/value pairs (last wins, unknown keys ignored, malformed values
keep defaults):

`service_name`, `node` (trimmed), `emit_access_events`,
`skip_paths` (comma list; present-empty clears defaults; trailing
`/` on entries is stripped), `audit_route_prefix` (leading `/`
ensured), `default_page_limit`, `max_page_limit`,
`pii_mode`/`privacy.pii_mode`, `ip_mode`/`privacy.ip_mode` (mode
values are case-insensitive; unrecognized values keep the default —
`Masked`/`Subnet`).

## Zero-socket test template

Everything dispatches in-memory through `neotales.web.TestClient`
(no sockets, no listener):

```blood
test "csrf rejection is audited" {
    let state = neotales.db.MemoryState.affected(.Sqlite, 1u64)
    let pipe = neotales.audit.AuditPipeline.new(Option.None, [neotales.audit.Sink.memory()], [], neotales.audit.PipelineConfig.new())?
    let bridge = neotales.audit.web.WebAuditBridge.new(pipe, cfg)
    defer bridge.release()
    provide { neotales.db.Db.Memory(move state), MyApp,
              neotales.web.AsExchange(web_cfg),
              neotales.web.SessionStore.Memory, neotales.web.EventSink.None,
              neotales.audit.web.WebAuditHook(bridge.share()),
              std.sys.Random.Live, std.sys.Clock.Fixed } {
        let client = neotales.web.TestClient.new()?
        assert client.call(http.TestReq.post("/submit")).status == 419u16
        assert bridge.record_count(0u64) >= 1u64   // sync memory sink
    }
}
```

For the list endpoint, use the real in-memory SQLite layer
(`std.sys.MemFs, std.sys.Clock.Fixed,
neotales.db.sqlite.SqliteDb(SqliteConfig.in_memory())`), apply
`AuditMigrationSpec` once, seed via `DbAuditSink.write_batch`, then
drive `GET /audit?...` through `TestClient` — see
`src/audit_web_tests.blood` ("GET audit over sqlite …") for the full
tenant-isolation / clamping / cursor-pagination pass. Note the
pipeline needs a static `neotales.db.Db` even for memory sinks
(`Db.Memory` above satisfies that in wiring tests).

## Layout

| File | Contents |
|---|---|
| `src/config.blood` | `AuditWebConfig` (+ builders, `from_pairs`, `clamped_limit`, `is_skipped_path`) |
| `src/hook.blood` | `WebAuditBridge`, `record_from_web_event`, `forward_web_event`, outcome-by-status helpers, layer `WebAuditHook` |
| `src/middleware.blood` | `record_http_audit` (+ tenant variant), `is_sink_only_event`, layer `WebAuditEventSink` |
| `src/routes.blood` | `parse_audit_query`, `mount_audit_routes`/`_at`, `AuditRouteIds`, `handle_audit_list`/`_sink`, `dispatch_audit_route`/`_sink`, JSON rendering |
| `src/audit_web_tests.blood` | 14 zero-socket tests (see below) |

Tests cover: pure mapping for all four event variants (incl.
message non-leakage and trace parsing), spine CSRF + opt-in access +
`/healthz` skipping through real `AsExchange`, access opted out by
default, spine rate-limit/host-error capture via
`WebAuditEventSink`, email masking + IPv4 `/24` truncation on
recorded entries, `record_http_audit` context extraction (principal,
IP via trusted proxy, request ID, `traceparent`, user agent,
metadata fallbacks), mount/mask compilation (incl. `u32.MAX`
saturating ids), oversized request fields bounded rather than
suppressing their records, bridge flush/shutdown/chain
passthroughs, config decoding edge cases (mixed-case modes, blank
query params, trailing-slash skip paths), and `GET /audit` over
SQLite `:memory:` (forced-tenant `403`, filters, seconds/nanosecond
windows, limit clamping, cursor pagination, `400` cases) plus a
memory-sink pass through the real `dispatch_audit_route_sink`.

## Verification

```sh
blood check
blood test lib/audit/web/
blood lint lib/audit/web/   # expect: ok: 0 lint findings
```
