# Reference

Capability map for `neotales.audit.web`, from its `src/` signatures.

## Supported

| Area | Surface |
| --- | --- |
| Config | `AuditWebConfig.new`, builders (`with_emit_access_events`, `with_service_name`, `with_node`, `with_privacy`, `with_skip_paths`, `with_page_limits`, `with_audit_route_prefix`), `from_pairs`, `clamped_limit`, `is_skipped_path` |
| Bridge | `WebAuditBridge.new(pipe, cfg)`, `.share()`, `.release()`, `.emit_record`, `.flush`, `.shutdown`, `.chain_state`, `.reconcile_chain`, `.buffered_failures`, `.buffered_waits_ms`, `.records(index)`, `.record_count(index)` |
| Layers | `WebAuditHook(bridge)` as `neotales.web.AuditEventHook`, `WebAuditEventSink(bridge)` as `neotales.web.EventSink` |
| Event mapping | `record_from_web_event`, `forward_web_event`, `audit_outcome_for_status`, `audit_outcome_for_error_status`, `is_sink_only_event` |
| Handler helpers | `record_http_audit`, `record_http_audit_in_tenant` |
| History route | `mount_audit_routes`, `mount_audit_routes_at`, `dispatch_audit_route`, `dispatch_audit_route_sink`, `handle_audit_list`, `handle_audit_list_sink`, `parse_audit_query`, `AuditRouteIds`, `RT_AUDIT_LIST` |
| Rendering | `audit_page_json`, `audit_record_json`, `audit_list_response`, `audit_error_to_web` |

Threading note: synchronous sinks run on the request thread. Put a
`BufferedSink` in the pipeline (from `neotales.audit`) when the audit
store can block, and flush or shut down the bridge at process exit
(`bridge.flush()?`, `bridge.shutdown()?`).

## Not yet supported

| Capability | Status |
| --- | --- |
| Write or delete endpoints on the audit history route | The mounted route is read-only (`GET` list); there is no POST, PUT or DELETE audit route in `src/` |
| Streaming or websocket audit feed | Not in `src/` |
| Admin authentication on the history route itself | Not built in: guard the mount with `neotales.auth.web` checks in your handler before dispatch |
| Cross-tenant listing by default | `forced_tenant` or the `tenant_id` query filter scopes results; there is no unscoped admin listing helper beyond passing `.None` yourself |

Blood and `pkg/http` are pre-alpha and unaudited. Do not use this package
with production traffic yet.
