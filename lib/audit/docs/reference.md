# Reference

Capability map for `neotales.audit`, from its `src/` signatures.

## Supported

| Area | Surface |
| --- | --- |
| Records | `AuditRecord.new`, `.new_at`, builders, `validate`, `encoded_bytes`, size caps `MAX_AUDIT_*` |
| Outcomes | `AuditOutcome` enum, `as_str`, `parse` |
| Privacy | `PrivacyPolicy.new`, `.with_modes`, `.with_pii_mode`, `.with_ip_mode`, `.apply`; `PiiLogMode`, `AuditIpMode`; email, IP and user-name formatters |
| Pipeline | `AuditPipeline.new(chained, sync, buffered, config)`, `emit`, `try_emit`, `flush`, `shutdown`, `is_closed`, buffered diagnostics accessors |
| Enrichment | `Enrichment.new`, `.with_ip`, `.with_node`, `.with_service_name`, `.with_user_name`, `.with_otel`; `PipelineConfig.with_enrichment`, `.with_privacy`, `.with_fail_on_sync_error` |
| Enrichment order | Enrichment runs first, then privacy, then dispatch: `prepare_record(config, record)` |
| Sinks | `Sink.memory`, `.log(policy)`, `.db_of(DbAuditSink)`, `.failing_of(FailingSink)`; `MemorySink`, `LogSink`, `DbAuditSink`; `SinkKind` |
| Buffered delivery | `BufferedSink.new(sink, QueueConfig)`, retry with backoff, failure records (`BufferedFailure`), delivered and dropped counters |
| Hash chain | `HashChainSink.new`, `.with_seed`, `.with_seed_and_count`, `verify_chain`, `verify_chain_head`, `verify_chain_with_head`, `compute_chain_hash`, `GENESIS_CHAIN_HASH`, `ChainState` |
| Queries | `AuditQuery.new` builders, `query_records`, `record_matches_query`, `sort_newest_first`, `AuditPage` with cursor pagination |
| Database schema | `AuditMigrationSpec`, `audit_schema_sql`, `audit_index_names`, identifier validation, `AuditError.from_db` |
| OTEL context | `AuditOtelContext.new`, `.from_traceparent`, `.to_traceparent`, builders, `merge_otel_context` (mismatched traces never merge) |
| HTTP seam | Separate package `neotales.audit.web` |

Outcomes per sink are reported as `SinkOutcome` with
`SinkDisposition` values; `DispatchReport.is_ok` reflects the
`fail_on_sync_error` policy, while `has_rejections` always shows sink
rejections.

## Not yet supported

| Capability | Status |
| --- | --- |
| Remote or network sinks (syslog, HTTP collectors) | No such sink in `src/`; wrap `Sink` writes yourself |
| CSV or bulk export formats | Not in `src/`; records render to log lines via `record_to_log_line` |
| Signed checkpoints anchored outside the database | Not implemented; head hash verification is local |
| HTTP routes for querying | Not in this package: use `neotales.audit.web` |
| Sampling or rate limiting of records | Not in `src/`; control emission at the call site |

Blood is pre-alpha and its crypto is unaudited. Do not treat hash-chain
output as a production tamper-evidence root.
