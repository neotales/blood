# neotales.audit — agent guide

Blood port of `vaelx-audit` (Rust, `~/work/rs/vaelx-audit/`). Facts
below are verified against this package's source and tests; do not
invent signatures. Deps are exactly `neotales.db`, `neotales.uuid`,
`neotales.retry` (test-only: `neotales.db.sqlite`). **Zero `http`,
`otel`, `config`, FFI, and network caps** — trace context is plain
strings; storage goes through the provided `neotales.db.Db`.

## Layout (all `namespace neotales.audit;`, files under `lib/audit/src/`)

- `error.blood` — `AuditError` (`Permanent`/`Transient`/`Uncertain`/
  `Closed`/`Halted`/`Validation`/`Unsupported`/`Db`, each fielded
  variant carries a sanitized `message`), `kind()`, `describe()`,
  `is_retryable()` (Transient only), `is_outcome_unknown()`
  (Uncertain/Halted), `from_db(DbError)` (writes; `SQLITE_BUSY`
  -> Transient), `from_db_read(DbError)` (reads; connection ->
  Transient). Both redact via `describe_redacted()`.
- `record.blood` — `AuditOutcome` (`Ok`/`Denied`/`Error`, `as_str`,
  `parse`), `AuditOtelContext` (+ `from_traceparent`/`to_traceparent`),
  `AuditRecord`, `validate()`, exact bounds as `MAX_*` consts
  (name 256, tenant/user 128, user_name 320, ip 128, node 255,
  user_agent/trace_state 2048, service_name 128, metadata 48 KiB,
  dimensions 16 KiB, total 64 KiB, no NUL, W3C hex non-zero IDs).
  `AuditRecord.new_at(name, id: Uuid, ts_unix_ns)` is the
  deterministic constructor; `new(name)` needs Clock+Random.
- `privacy.blood` — `PrivacyPolicy` (`PiiLogMode` Full/Masked/Omitted,
  default Masked; `AuditIpMode` Full/Subnet/Omitted, default Full),
  `redact_email`, `redact_user_name`, `truncate_ip` (IPv4 /24,
  IPv6 /48), `format_user_name`, `format_ip`, `apply(record)`.
- `sink.blood` — `AuditSink` service + layers `AuditSink.Memory`,
  `AuditSink.Log(policy)`, `AuditSink.Db(table)`; concrete
  `MemorySink`, `LogSink` (canonical JSON lines via `record_to_log_line`),
  `FailingSink` (scripted; `attempts()` observable), tagged `Sink`
  (`Sink.memory()`, `Sink.log(p)`, `Sink.db_of(db)`, `Sink.failing_of(f)`,
  `Sink.write/query_sink/get_by_id/records` — all need `neotales.db.Db`).
- `hash_chain.blood` — `canonical_encode` (sorted keys, dedupe
  last-wins), `compute_chain_hash` (`SHA256("vaelx-audit/chain-hash/v1"
  || NUL || canonical)`), `GENESIS_CHAIN_HASH`, `META_CHAIN_*`,
  `ChainState` (Active/Halted), `HashChainSink`
  (`new`/`with_seed`/`with_seed_and_count`/`append(mut record)`/
  `state`/`head_hash`/`reconcile`), `verify_chain`,
  `verify_chain_head`, `verify_chain_with_head`.
- `pipeline.blood` — `AuditPipeline.new(chained: Option<HashChainSink>,
  sync: Vec<Sink>, buffered: Vec<BufferedSink>, config)`,
  `emit(move record) -> DispatchReport` (never fails; error rides in
  the report), `try_emit`, `flush`, `shutdown`,
  `chain_state`, `reconcile_chain`, accessors
  (`sync_memory_records(i)`, `sync_log_lines(i)`,
  `buffered_memory_records(i)`, `buffered_failures()`, `buffered_waits_ms()`,
  `buffered_failing_attempts(i)`, `drain_buffered_failures()`,
  `clear_buffered_diagnostics()`),
  `PipelineConfig`, `Enrichment`, `QueueConfig`, `BufferedSink`.
- `query.blood` — `AuditQuery` (`tenant_id`, `user_id`, `name`,
  `outcome`, `since_unix`, `until_unix`, `limit`=50 clamped
  1..=1000, `cursor`), `AuditPage` (+`next_cursor`),
  `record_matches_query`, `query_records`, newest-first order.
- `db_sink.blood` — `DbAuditSink` (`new`/`in_schema`/`write_record`/
  `write_batch`/`query_sink`/`get_by_id`/`all_records`),
  `AuditMigrationSpec` (`new`/`in_schema`/`with_ledger`/`module()` ->
  `neotales.db.MigrationModule`/`config()`/`schema_sql(dialect)`),
  `audit_schema_sql[_in_schema]`, identifier validators
  (table <= 49 B, ledger <= 55 B, generic <= 63 B lowercase).
- `audit_tests.blood` — the comprehensive suite (run it).

## Minimal wiring (copy-paste)

```blood
// App root: migrate once, then emit through a chained DB pipeline.
provide {
    std.sys.Host,
    neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()),
} {
    let spec = neotales.audit.AuditMigrationSpec.new("vaelx_audit")?
    neotales.db.MigrationRunner.with_config(.Sqlite, spec.config())?.apply_modules([spec.module()?])?
    let db_sink = neotales.audit.DbAuditSink.new("vaelx_audit")?
    let chained = neotales.audit.HashChainSink.new(neotales.audit.Sink.db_of(db_sink))
    let pipe = neotales.audit.AuditPipeline.new(.Some(chained), [], [],
        neotales.audit.PipelineConfig.new()
            .with_privacy(neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet)))?
    let report = pipe.emit(move record)   // no `fails` row on emit: error rides in the report
    assert report.is_ok()
}
```

Zero-socket test template:

```blood
test "pipeline masks after enrichment" {
    provide { neotales.db.Db.Memory(neotales.db.MemoryState.affected(.Sqlite, 1u64)) } {
        let pipe = neotales.audit.AuditPipeline.new(.None, [neotales.audit.Sink.memory()], [],
            neotales.audit.PipelineConfig.new().with_privacy(neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet)))?
        let report = pipe.emit(move record)   // no `fails` row on emit: error rides in the report
        assert pipe.sync_memory_records(0u64)[0].user_name == .Some("al***@acme.com")
    }
}
```

For storage behaviour use the real in-memory SQLite layer
(`std.sys.MemFs, std.sys.Clock.Fixed, SqliteDb(SqliteConfig.in_memory())`)
plus `apply_modules` as above — see `audit_tests.blood` ("db sink
sqlite roundtrip triggers and pagination").

## Invariants (do not break)

1. **Privacy after enrichment, always.** `prepare_record` stamps
   enrichment (including enricher `user_name`/`ip` overwrites) and
   only then applies `PrivacyPolicy`. Never move the policy pass
   earlier, and never let sinks see unprepared records from
   `AuditPipeline.emit`.
2. **Hash chain is fail-closed.** `head_hash` advances only on inner
   `Ok`; `Permanent`/`Transient` keep the head; `Uncertain` halts
   until `reconcile` with an externally verified head. Never retry
   an `Uncertain` write blindly, and never hand-edit
   `chain_prev_hash`/`chain_hash` metadata.
3. **Never run DDL on write.** `DbAuditSink`/`AuditSink.Db` assume
   the table exists; apply `AuditMigrationSpec.module()` through a
   `MigrationRunner` (its `config()` ledger/module settings) first.
   ClickHouse/D1 are DDL-only: runtime ops fail `Unsupported`.
4. **`emit` needs `neotales.db.Db` statically** even for memory-only
   pipelines (a held `Sink` may be a DB sink). Provide a `Db` layer
   (canned `Db.Memory` in wiring tests) or sinks won't typecheck.
5. **Buffered delivery is synchronous at drain points** (`flush`,
   `shutdown`, batch-full). Retry waits are computed with
   `neotales.retry` decorrelated jitter and recorded, not slept;
   only `Transient` retries. Poison pills land in
   `buffered_failures()` and never block later records. Retained
   diagnostics are bounded rings (`MAX_BUFFERED_FAILURES` /
   `MAX_BUFFERED_WAITS_MS`, most-recent kept, exact lifetime
   `failure_count()`); drain/clear via `BufferedSink.drain_failures()`
   / `clear_diagnostics()` or the `AuditPipeline` equivalents.
   `DbAuditSink.write_batch` is non-atomic (validate-all, one shared
   INSERT, rows before a failure stay committed).
6. **Errors never echo record content, SQL, hosts, or values.**
   Messages are fixed strings + logical sink names; DB errors pass through `AuditError.from_db` (writes) /
   `AuditError.from_db_read` (reads); both use
   `DbError.describe_redacted()` because some providers forward raw
   server text. Writes: post-send connection drop -> `Uncertain`,
   `SQLITE_BUSY` contention -> `Transient`. Reads: connection ->
   `Transient` (never halts a chain).
7. **One canonical serializer everywhere** (`canonical_encode`):
   chain hashes, DB JSON columns, log lines, and encoded-size
   accounting must stay byte-identical. Changing it changes every
   golden hash — update `audit_tests.blood` vectors deliberately.

## Anti-patterns

- Storing raw emails/IPs "for debugging" in metadata — validate and
  the bounds will still pass; the privacy guarantee is about
  `user_name`/`ip` fields. Keep raw PII out of records entirely.
- Hand-rolling SQL for the audit table — use `DbAuditSink` (dialect
  placeholders, quoting, strict decode) and the migration spec.
- Calling `AuditSink.write` expecting fan-out — the service is one
  provided sink; fan-out lives in `AuditPipeline` over `Sink` values.
- Treating a `LogSink` as a queryable store — it holds lines
  (`log_lines()`), `records()` is empty and queries return empty pages.
- Assuming `cursor` restarts on unknown IDs — it fails `Validation`.
  Pass back exactly `AuditPage.next_cursor`.
- Editing `chain_hash` metadata to "repair" a record — recompute via
  `compute_chain_hash` or re-seal through `HashChainSink.append`.

## Gates

From the workspace root: `blood check`, `blood test lib/audit/`,
`blood lint`. Commit on the work branch; only touch `lib/audit/`
for this package (root `AGENTS.md` and `lib/README.md` are owned by
the integrator).
