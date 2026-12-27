# Recipes

`neotales.audit.web` maps `neotales.web` events into `neotales.audit`
records and mounts a tenant-scoped audit history endpoint. Security
events are recorded by default; access events are opt-in with
`emit_access_events`. Names below are from `lib/audit/web/src/`.

## Wire the bridge

```blood
let cfg = neotales.audit.web.AuditWebConfig.new()
assert !cfg.emit_access_events
let pipe = neotales.audit.AuditPipeline.new(
    .None, [neotales.audit.Sink.memory()], [],
    neotales.audit.PipelineConfig.new())?
let bridge = neotales.audit.web.WebAuditBridge.new(pipe, cfg)
```

Provide the bridge as both web services so the exchange spine forwards
security events:

```blood
provide {
    neotales.audit.web.WebAuditHook(bridge.share()),
    neotales.audit.web.WebAuditEventSink(bridge.share()),
    std.sys.Random, std.sys.Clock, neotales.db.Db,
} {
    // serve the app
}
```

`WebAuditHook` is the `neotales.web.AuditEventHook` layer;
`WebAuditEventSink` is the `neotales.web.EventSink` layer. Both need
`{ neotales.db.Db, std.sys.Clock, std.sys.Random }` because the pipeline
may write to a database sink synchronously on the request thread. Use a
buffered sink in the pipeline for live reactors that cannot block.

## Configure recording

```blood
let cfg2 = neotales.audit.web.AuditWebConfig.new()
    .with_emit_access_events(true)
    .with_service_name("api")
    .with_node("node-1")
    .with_privacy(neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet))
    .with_skip_paths(["/healthz", "/readyz"])
    .with_page_limits(50u64, 200u64)
    .with_audit_route_prefix("/audit")
assert cfg2.is_skipped_path("/healthz")
assert cfg2.clamped_limit(.None) == 50u64
```

Defaults: `AuditWebConfig.new()` records security events only, uses
`PrivacyPolicy` modes Masked and Subnet, page limit
`DEFAULT_PAGE_LIMIT` with cap `DEFAULT_MAX_PAGE_LIMIT`, and route prefix
`DEFAULT_AUDIT_ROUTE_PREFIX` (`/audit`). `from_pairs(pairs)` builds a
config from key-value pairs (for example from `neotales.config`).

## Record an event by hand from a handler

```blood
let bridge: neotales.audit.web.WebAuditBridge = shared_bridge
let report = neotales.audit.web.record_http_audit(
    bridge, ctx, "http.probe", .Ok, .Some("{\"action\":\"probe\"}"))?
```

`record_http_audit` stamps request id, client IP, principal, user agent
and trace context from the `Ctx`. `record_http_audit_in_tenant(bridge,
ctx, tenant_id, name, outcome, metadata_json)` forces the tenant.
`metadata_json` must be a JSON object string or `.None`; invalid JSON
records an error outcome instead of failing the request.

Map events yourself when you need pure control:

```blood
let record: Option<neotales.audit.AuditRecord> =
    neotales.audit.web.record_from_web_event(event.clone(), cfg)?
match record {
    .Some(r) => {
        let report = neotales.audit.web.forward_web_event(bridge, event)?
    }
    .None => (),
}
```

`record_from_web_event` returns `.None` for events the config filters
out (access events when `emit_access_events` is off, skipped paths).
`is_sink_only_event(event)` reports which web events only feed the
event sink. Outcome mapping: `audit_outcome_for_status(status)` and
`audit_outcome_for_error_status(status)`.

## Mount the audit history endpoint

```blood
let router = neotales.web.WebRouter.new()
let (router2, ids) = neotales.audit.web.mount_audit_routes(mut router, "/audit", true)
```

`mount_audit_routes_at(mut router, prefix, worker, base_id)` is the form
with an explicit route-id base. `worker: bool` marks the route as worker
lane work. Dispatch in `handle_ctx`:

```blood
match neotales.audit.web.dispatch_audit_route_sink(
    mut ctx, cfg, ids, .None, sink) {
    .Some(resp) => resp,
    .None => neotales.web.unmatched_ctx_response(ctx),
}
```

`dispatch_audit_route` takes a `DbAuditSink`; `dispatch_audit_route_sink`
takes any `neotales.audit.Sink`. `forced_tenant: Option<str>` pins the
tenant (use it when the route is mounted per tenant); `.None` reads the
tenant from query parameters. `handle_audit_list` and
`handle_audit_list_sink` are the direct handler forms.
`parse_audit_query(ctx, cfg, forced_tenant)` shows the accepted filters:
tenant, user, name, outcome, since and until windows, limit and cursor.

`audit_page_json(page)` and `audit_record_json(record)` render the wire
format; `audit_list_response(page)` wraps it as an `http.Response`.
`audit_error_to_web(e)` maps `AuditError` to `WebError`.
