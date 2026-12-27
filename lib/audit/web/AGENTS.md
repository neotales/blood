# neotales.audit.web — agent guide

HTTP seam joining `neotales.audit` + `neotales.web`
(`lib/audit/web/`, `namespace neotales.audit.web`). Read `README.md`
first (mapping table, wiring contract, query keys); this file is the
copy-pasteable contract. Only edit inside `lib/audit/web/` (plus the
root `package.lock` entry `blood pkg lock` maintains). Do not edit
`lib/README.md` or the root `AGENTS.md` for this package.

## Hard rules

- **Pre-alpha.** Blood and `pkg/http` are unaudited; never present as
  production-ready.
- **The pipeline is authoritative for privacy.** Records go through
  `AuditPipeline.emit` unchanged; this package adds mapping only. Two
  bridge-side exceptions exist because the pipeline cannot see them:
  email-shaped principals go to `user_name` (masked), never
  `user_id`; IPv4/email rate-limit keys are sanitized before landing
  in dimensions. Do not add new raw-identifier paths into
  metadata/dimensions without the same treatment.
  `AuditWebConfig.privacy` defaults fail-safe (`Masked`/`Subnet`)
  because the bridge cannot read the pipeline's policy back — mirror
  a *stricter* pipeline policy (e.g. `.Omitted` IPs) here explicitly
  or dimension IP keys keep `/24` granularity. Email-shaped
  dimension keys are masked even under `PiiLogMode.Full`.
- **Request fields are bounded before stamping.** `User-Agent`/
  `tracestate` (CR/LF/NUL stripped on the latter), `client_ip`
  (parseable IP or absent), principal, tenant, node/service, and
  `path`/`method`/`request_id` are truncated/sanitized to their
  audit bounds in `bounded_text`/`sanitized_client_ip`/
  `sanitized_trace_state` (`src/config.blood`). Never stamp a raw
  request value: one oversized field makes `AuditRecord.validate()`
  reject the whole record and the hook layers discard the report —
  silent audit suppression. Numeric dimensions use
  `std.json.Value.from_u64`, never `to_i64()` (negative wrap).
- **`http.error` never copies the web error message** into the record
  (it may carry unredacted detail; metadata is not privacy-scrubbed).
- **Access recording is opt-in** (`emit_access_events`, default
  `false`) and always honors `skip_paths`. Security events cannot be
  disabled through this package.
- **Tenant isolation is fail-closed.** `forced_tenant` rejects a
  foreign `tenant_id` query with `403`; never silently widen scope.
  Error messages are fixed strings — never echo cursors, filters,
  outcomes, or store detail into problems.
- **No DDL on request.** `DbAuditSink` assumes the table exists;
  apply `AuditMigrationSpec` at startup. The list handler never
  creates tables.
- **The list endpoint does no authentication.** Mount behind your
  guard; `forced_tenant` comes from the authenticated principal.
- **Blocking work off the reactor.** Mount with `worker: true`
  (SQL); loopback dispatch runs it inline, live reactors need a
  worker lane. The **write path blocks too**: `WebAuditHook`/
  `WebAuditEventSink` run `AuditPipeline.emit` synchronously under
  the bridge mutex on the spine's reactor thread (`check_head`/
  `handle`), so a sync `DbAuditSink` does SQL `INSERT` I/O inline
  during requests. For live reactors use a `BufferedSink` and drain
  it off-reactor via `bridge.flush()`/`bridge.shutdown()`; the
  bridge also forwards `chain_state()`/`reconcile_chain()`/
  `buffered_failures()`/`buffered_waits_ms()` so buffered/chained
  pipelines are never stranded behind the handle.
- **Bridge handles are linear.** Every `WebAuditBridge` handle
  (`new`/`share`/layer copies) is released exactly once (`defer
  bridge.release()`; layers `defer` their own release). Provide
  `std.sys.Random.Live` + `Clock.Live` in production — fixed test
  layers repeat UUIDv7 bytes and the DB sink rejects duplicates.

## Layout

| File | Contents |
|---|---|
| `src/config.blood` | `AuditWebConfig`, `DEFAULT_*` consts, `from_pairs`, `clamped_limit`, `is_skipped_path` |
| `src/hook.blood` | `WebAuditBridge`, `record_from_web_event`, `forward_web_event`, `audit_outcome_for_status`/`_for_error_status`, layer `WebAuditHook` |
| `src/middleware.blood` | `record_http_audit`/`_in_tenant`, `is_sink_only_event`, layer `WebAuditEventSink` |
| `src/routes.blood` | `parse_audit_query`, `mount_audit_routes`/`mount_audit_routes_at`, `AuditRouteIds` (`RT_AUDIT_LIST`, `AUDIT_ROUTE_COUNT`), `handle_audit_list`/`_sink`, `dispatch_audit_route`/`_sink`, `audit_record_json`/`audit_page_json`/`audit_list_response`, `audit_error_to_web` |
| `src/audit_web_tests.blood` | 14 zero-socket tests |

## Exact signatures (most-used)

```blood
pub struct AuditWebConfig { service_name = "", node = "",
    privacy = PrivacyPolicy{Masked, Subnet}, emit_access_events = false,
    skip_paths = ["/healthz", "/readyz", "/metrics"],
    audit_route_prefix = "/audit", default_page_limit = 50,
    max_page_limit = 200 }
AuditWebConfig.from_pairs(pairs: Vec<(str, str)>) -> AuditWebConfig
AuditWebConfig.clamped_limit(cfg, requested: Option<u64>) -> u64
WebAuditBridge.new(pipe, cfg) / .share() / .release() / .config()
    / .records(index) / .record_count(index) / .emit_record(record)
    / .flush() / .shutdown()          // -> FlushReport, needs Db
    / .chain_state() / .reconcile_chain(head_hash, count)  // reconcile fails AuditError
    / .buffered_failures() / .buffered_waits_ms()
record_from_web_event(event, cfg) -> Option<AuditRecord>
    needs { std.sys.Clock, std.sys.Random }
forward_web_event(bridge, event) -> DispatchReport
    needs { neotales.db.Db, std.sys.Clock, std.sys.Random }
pub layer WebAuditHook(move bridge): neotales.web.AuditEventHook
    needs { neotales.db.Db, std.sys.Clock, std.sys.Random }
pub layer WebAuditEventSink(move bridge): neotales.web.EventSink  // same needs
record_http_audit(bridge, ctx, name, outcome, metadata_json: Option<str>)
    -> DispatchReport   // same needs; _in_tenant adds tenant_id: str
parse_audit_query(ctx, cfg, forced_tenant: Option<str>) -> AuditQuery
    fails { neotales.web.WebError }
mount_audit_routes(mut router, prefix, worker)
    -> (neotales.web.WebRouter, AuditRouteIds)
mount_audit_routes_at(mut router, prefix, worker, base_id: u32) -> AuditRouteIds
handle_audit_list(ctx, cfg, forced, sink: DbAuditSink) -> http.Response
    needs { neotales.db.Db }   // _sink variant takes neotales.audit.Sink
dispatch_audit_route(mut ctx, cfg, ids, forced, sink) -> Option<http.Response>
```

## Wiring templates

Spine capture (app root):

```blood
let bridge = neotales.audit.web.WebAuditBridge.new(pipe, cfg)
defer bridge.release()
provide { neotales.web.AsExchange(web_cfg), neotales.web.SessionStore.Memory,
          neotales.audit.web.WebAuditEventSink(bridge.share()),
          neotales.audit.web.WebAuditHook(bridge.share()),
          neotales.db.Db..., std.sys.Random.Live, std.sys.Clock.Live } { ... }
```

`WebAuditEventSink` forwards only `RateLimited`/`Error` (the spine
sends those solely to `EventSink`); `WebAuditHook` covers
`CsrfRejected`/`Access`. Do not hand-emit `RateLimited`/`Error` via
`neotales.web.emit_event` while the sink is provided (double-record).

List endpoint in a hand-written `WebApp`:

```blood
fn register(mut router: neotales.web.WebRouter) {
    let _ids = neotales.audit.web.mount_audit_routes_at(mut router, "/audit", true, 100u32)
}
fn handle_ctx(mut ctx: neotales.web.Ctx) -> http.Response {
    match neotales.audit.web.dispatch_audit_route(mut ctx, cfg, ids, Option.Some(tenant), sink) {
        .Some(r) => r,
        .None => neotales.web.unmatched_ctx_response(ctx),
    }
}
```

Zero-socket tests: `Db.Memory(MemoryState.affected(.Sqlite, 1u64))`
for wiring-only pipelines, fixed clock + live random, `TestClient`
over `AsExchange`; real SQLite via
`SqliteDb(SqliteConfig.in_memory())` + `AuditMigrationSpec` for the
endpoint. See `src/audit_web_tests.blood`.

## Blood idioms that bite here

- `let` is mutable — never `let mut`; pass bare variables/fields to
  read-borrow params (lint `needless_clone` is zero-tolerance: this
  package lints `ok: 0 lint findings`). Clone only into owned
  results (JSON `Str { value }`, pushes, returns).
- Query values arrive via `Ctx.query`/`query_u64` (the latter fails
  `WebError.BadRequest` — exactly the `parse_audit_query` contract).
- `AccessRecord.trace_id` from the spine is a formatted
  `traceparent` (`std.log.SpanContext.to_traceparent`), not a bare trace ID — parse
  it as one; hand-built records may carry bare hex.
- Spine `client_ip` is `"unknown"` under loopback unless trusted
  proxies are configured (`ProxyConfig.trusted` + `X-Forwarded-For`).
- Catch arms: name variants; `_ => ?` re-fails inside `fails` fns.

## Anti-patterns

- Providing only `WebAuditHook` and wondering why rate limits are
  missing (use `WebAuditEventSink` too), or providing the sink and
  hand-emitting `RateLimited` (double records).
- Running a synchronous `DbAuditSink` pipeline behind a live reactor
  (hook/sink emits block it under the bridge mutex), or parking a
  `BufferedSink`/`HashChainSink` in the bridge and never calling
  `bridge.flush()`/`shutdown()`/`reconcile_chain()` — records strand
  in the queue and a halted chain stays halted.
- `emit_access_events: true` without reviewing `skip_paths` volume,
  or with the fixed test random/clock layers in production.
- Mounting `GET /audit` unauthenticated, or passing a client-supplied
  tenant as `forced_tenant`.
- Putting raw emails/IPs/keys into `metadata_json` — the pipeline
  does not scrub metadata; the bridge only sanitizes the fields
  listed above.
- Querying a `LogSink` through the list endpoint (empty by
  definition) or running DDL inside a handler.

## Verification (must run, report exact output)

```sh
blood check
blood test lib/audit/web/
blood lint lib/audit/web/   # expect: ok: 0 lint findings
```

Commit on the current task branch (never
`main`/`master`). Known upstream gap (outside this package's scope):
`neotales.web`'s spine emits `RateLimited`/`Error` only to
`EventSink`, never to `AuditEventHook` (`lib/web/src/app.blood`);
`WebAuditEventSink` is the in-scope workaround.
