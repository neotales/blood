# Recipes

All names below are exported by `lib/audit/src/`. A record is built,
validated, optionally privacy-filtered, then emitted to synchronous sinks
and buffered sinks by `AuditPipeline`. Privacy runs after enrichment, so
an enricher cannot reintroduce an unmasked value.

## Build and validate a record

```blood
let record = neotales.audit.AuditRecord.new_at(
    "auth.sign_in",
    neotales.uuid.Uuid.parse("01890f3a-3c2a-7b1d-8e5f-0123456789ab")?,
    1700000000000000000i64,
).with_outcome(.Denied).with_user_name("ada@example.com")
record.validate()?
```

`new_at(name, id, timestamp_unix_ns)` is the deterministic constructor.
`new(name)` mints a UUID and timestamp from the clock and random services.
Builders: `with_tenant_id`, `with_user_id`, `with_user_name`,
`with_user_name_mode`, `with_user_name_raw`, `with_ip`, `with_ip_mode`,
`with_node`, `with_user_agent`, `with_outcome`, `with_dimension`,
`with_metadata`, `with_otel`. `AuditOutcome` parses from strings with
`AuditOutcome.parse(s)` and renders with `.as_str()`.

## Emit through a pipeline with a memory sink

```blood
let config = neotales.audit.PipelineConfig.new()
    .with_privacy(neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet))
    .with_enrichment(
        neotales.audit.Enrichment.new()
            .with_service_name("api")
            .with_node("node-1"))
let pipe = neotales.audit.AuditPipeline.new(
    .None, [neotales.audit.Sink.memory()], [], config)?
let report = pipe.emit(move record)
assert report.is_ok()
assert report.all_accepted()
let stored: Vec<neotales.audit.AuditRecord> = pipe.sync_memory_records(0u64)
assert stored.len() == 1u64
```

`emit` never throws for sink failures: it returns a `DispatchReport`
(`.is_ok()`, `.all_accepted()`, `.has_rejections()`). With the default
`fail_on_sync_error(true)`, the first failing synchronous sink fails the
report while later sinks still run. `try_emit` is the fallible form.
`pipe.flush()?` and `pipe.shutdown()` drain buffered sinks; after
shutdown, `emit` reports a closed error. A pipeline with no sinks at all
fails construction with a validation error.

## Redact with a privacy policy

```blood
let policy = neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet)
let safe_record = policy.apply(record)
```

`PrivacyPolicy.new()` defaults to `(.Masked, .Full)`: masked user names
and full IPs. `AuditIpMode` also has `.Subnet` and `.Omitted` forms
(check with `AuditIpMode.parse("subnet")`), and `PiiLogMode` also has
`.Omitted` and `.Full`. Helpers: `redact_email`,
`redact_user_name`, `truncate_ip`, `format_ip(raw, mode)`,
`format_user_name(raw, mode)`.

## Query records

```blood
let page = neotales.audit.query_records(
    all_records,
    neotales.audit.AuditQuery.new()
        .with_tenant_id("t1")
        .with_outcome(.Denied)
        .with_since_unix(1_700_000_000i64)
        .with_limit(50u64))?
assert page.total >= page.items.len().to_u64()
```

`AuditQuery` builders: `with_name`, `with_user_id`, `with_cursor` (pass
`page.next_cursor` for the next page), `with_until_unix`.
`effective_limit` clamps to `MAX_AUDIT_QUERY_LIMIT` (1000 per the tests:
limit 0 gives page limit 1, limit 5000 gives 1000). `sort_newest_first`
orders a record vector newest first. `MemorySink.query(q)` and
`DbAuditSink.query_sink(q)` run the same query against a store.

## Hash-chain tamper evidence

```blood
let chained = neotales.audit.HashChainSink.new(neotales.audit.Sink.memory())
let pipe2 = neotales.audit.AuditPipeline.new(
    .Some(chained), [], [], neotales.audit.PipelineConfig.new())?
let _r = pipe2.emit(move record2)
match pipe2.chain_state() {
    .Some(.Active { head_hash, appended_count }) => {
        assert appended_count == 1u64
    }
    _ => assert false,
}
```

Seal with `HashChainSink.new(inner)` or `HashChainSink.with_seed(inner,
seed_hash)?` and verify stored records with
`verify_chain(records, GENESIS_CHAIN_HASH)`,
`verify_chain_head(records, prev_hash)` (returns the head hash), or
`verify_chain_with_head(records, prev_hash, expected_head, expected_count)?`.
The chained sink writes first, then the pipeline mirrors to other sinks,
so a chain failure rejects the record everywhere. `reconcile_chain` on
the pipeline re-aligns a chain after an operator-confirmed repair.
Hash-chain hashing uses Blood pre-alpha crypto: do not treat the head
hash as a production tamper-evidence root.

## Use a database sink

```blood
let sink = neotales.audit.DbAuditSink.new("audit_events")?
let spec = neotales.audit.AuditMigrationSpec.new("audit_events")?
// spec.module() and spec.schema_sql(dialect) drive migrations;
// DbAuditSink.write_record / write_batch need the Db service.
```

`DbAuditSink.in_schema(schema, table)` qualifies the table.
`audit_schema_sql(dialect, table)` and `audit_index_names(table)` render
the DDL. Table and schema identifiers are validated
(`validate_table_identifier`, `validate_identifier`); unsafe names fail
with `AuditError` before any SQL runs.

## Buffer and retry failing sinks

```blood
let queue = neotales.audit.QueueConfig.new()
    .with_capacity(1024u64)
    .with_batch_size(50u64)
    .with_max_attempts(5u64)
    .with_backoff_ms(100u64, 5000u64)
let buffered = neotales.audit.BufferedSink.new(neotales.audit.Sink.memory(), queue)?
```

`BufferedSink.enqueue` returns a `SinkOutcome` (`.enqueued(name)` or
`.rejected(name, error)`). Diagnostics: `delivered_count`,
`dropped_count`, `failure_count`, `failures()`, `waits_ms()`,
`queued_count`, `queued_bytes`. `Sink.failing_of(FailingSink.fail_first(
name, error, count))` builds a test sink that fails its first `count`
writes: `AuditError.transient(sink, msg)`, `.permanent(...)` and
`.uncertain(...)` classify failures; `is_retryable(e)` and
`is_outcome_unknown(e)` read the classification.
