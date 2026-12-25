# neotales.audit (Blood)

Structured audit records with privacy redaction, a tamper-evident
SHA-256 hash chain, a routing pipeline with a bounded retry queue,
and multi-dialect database sinks. A Blood port of
[`vaelx-audit`](https://github.com/neotales/vaelx-audit) (Rust) with
the same record bounds, privacy rules, and fail-closed chain
semantics.

Dependencies: `neotales.db`, `neotales.uuid`, `neotales.retry` — and
nothing else. **Zero `http`, `otel`, `config`, or FFI dependencies**
and zero network capabilities: trace context arrives as plain W3C
strings, and storage goes through the `neotales.db.Db` service you
provide. Blood and its crypto are pre-alpha and unaudited (see the
workspace `AGENTS.md`); do not use the hash chain as a production
tamper-evidence root until an independent crypto audit of the
stdlib SHA-256 implementation.

## Install

This package lives at `lib/audit` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood --path lib/audit   # no version tag is published yet; pin a commit instead
```

All symbols live in the `neotales.audit` namespace; examples below
are written as a consumer would (full `neotales.audit.` prefixes).

## Records

`AuditRecord` is the canonical, sink-agnostic event: UUIDv7 `id`,
`name`, `outcome` (`Ok`/`Denied`/`Error`), `timestamp_unix_ns`,
optional `tenant_id`/`user_id`/`user_name`/`ip`/`user_agent`/`node`,
an `AuditOtelContext` (plain W3C `trace_id`/`span_id`/
`parent_span_id`/`trace_flags`/`trace_state`/`service_name`
strings), and JSON-object `metadata`/`dimensions`
(`std.json.Value`).

```blood
let rec = neotales.audit.AuditRecord.new_at(
        "auth.sign_in",
        neotales.uuid.Uuid.parse("01890f3a-3c2a-7b1d-8e5f-0123456789ab")?,
        1700000000000000000i64,
    )
    .with_outcome(.Denied)
    .with_tenant_id("acme")
    .with_user_id("u-001")
    .with_user_name("wfischer@acme.com")          // masked by default -> wf******@acme.com
    .with_ip_mode("203.0.113.42", .Subnet)        // -> 203.0.113.0/24
    .with_metadata("reason", std.json.Value.Str { value: "invalid_totp" })
rec.validate()?
```

`AuditRecord.new(name)` mints a fresh UUIDv7 at the current clock
(needs `std.sys.Clock` + `std.sys.Random`); `new_at` is the
deterministic form tests use.

### Exact validation bounds (vaelx-audit parity)

`validate()` enforces, with `Validation` errors that name the field
but never echo its value:

| Field | Bound |
| --- | --- |
| `name` | 1..=256 bytes, non-blank, no NUL |
| `tenant_id`, `user_id` | 1..=128 bytes, no NUL |
| `user_name` | 1..=320 bytes, no NUL |
| `ip` | 1..=128 bytes, no NUL |
| `node` | 1..=255 bytes, no NUL |
| `user_agent` | 1..=2048 bytes, no NUL |
| `otel.trace_state` | 1..=2048 bytes, no NUL/CR/LF |
| `otel.service_name` | 1..=128 bytes, no NUL |
| `metadata` (canonical JSON) | <= 48 KiB, object, no NUL anywhere |
| `dimensions` (canonical JSON) | <= 16 KiB, object, no NUL anywhere |
| total encoded size | <= 64 KiB |
| `trace_id` / `span_id` | 32 / 16 hex chars, non-zero (W3C) |

Encoded size = 36 (UUID text) + name + outcome tag + 8 (timestamp) +
each present text field + 8 for trace flags + canonical sizes of
both JSON payloads (`AuditRecord.encoded_bytes()`).

## Privacy

`PrivacyPolicy` (`PiiLogMode`: `Full`/`Masked`/`Omitted` for
`user_name`; `AuditIpMode`: `Full`/`Subnet`/`Omitted` for `ip`;
defaults `Masked` + `Full`) is applied by the pipeline **after
enrichment, always** — so an enricher that stamps a raw email or IP
onto the record cannot leak it downstream. `LogSink` applies its
own policy again on direct writes.

Email/name masking keeps 0–2 leading characters per token and masks
the rest with `*` (`wfischer@acme.com` -> `wf******@acme.com`,
`alice smith` -> `al*** sm***`, `bob` -> `b**`); ambiguous emails
(missing/double `@`, empty parts, whitespace, non-domain tails)
become `[redacted]`. Masking is idempotent. IP subnet mode keeps
`/24` for IPv4 and `/48` for IPv6 (canonical already-truncated
networks pass through; arbitrary CIDRs and garbage become
`[redacted]`).

```blood
let policy = neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet)
let redacted = policy.apply(record)   // AuditRecord -> AuditRecord
```

## Sinks

Two complementary surfaces, because Blood has no trait-object sinks
and closures cannot be stored in structs:

1. **`AuditSink` service** — provide one layer lexically:
   `AuditSink.Memory`, `AuditSink.Log(policy)`, or
   `AuditSink.Db(table)` (needs a `neotales.db.Db` layer beside it).
   Call `AuditSink.write(record)?`, `AuditSink.write_batch(records)?`,
   `AuditSink.query(q)?`, `AuditSink.get_by_id(id)?`,
   `AuditSink.records()?`, `AuditSink.log_lines()`, `AuditSink.name()`.
2. **Concrete sink values** — `MemorySink`, `LogSink`, `DbAuditSink`,
   `FailingSink` (scripted failures for tests), composed by the
   pipeline as tagged `Sink` values (`Sink.memory()`, `Sink.log(p)`,
   `Sink.db_of(db)`, `Sink.failing_of(f)`).

`LogSink` appends one canonical JSON line per record to its in-memory
buffer (drain `lines()` into your logger); `MemorySink` keeps
insertion order and answers the shared query semantics.

## Pipeline

`AuditPipeline.new(chained, sync_sinks, buffered_sinks, config)`
routes each emit: admission gate (closed after `shutdown`) ->
enrichment (`Enrichment`: default node/service name, ambient trace
merge, enricher `user_name`/`ip` overwrites) -> **final privacy
pass** -> validation -> optional authoritative `HashChainSink` ->
sync mirrors -> buffered queues. Mirrors only ever see the sealed
record; if the chained sink fails, mirrors are reported `Rejected`
("skipped") and nothing is queued for them.

`emit` returns a `DispatchReport` (per-sink outcomes + optional
error) instead of failing, so partial dispatch stays observable;
`try_emit` is the `fails`-row form. `emit` needs `neotales.db.Db`
statically (a held sink may be a DB sink), so provide a `Db` layer
even for memory-only pipelines — tests use the canned
`neotales.db.Db.Memory` layer for that.

```blood
let pipe = neotales.audit.AuditPipeline.new(
    .None,
    [neotales.audit.Sink.memory()],
    [],
    neotales.audit.PipelineConfig.new()
        .with_privacy(neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet))
        .with_enrichment(neotales.audit.Enrichment.new().with_node("auth-01").with_service_name("vaelspire")),
)?
let report = pipe.emit(move record)   // emit() never fails: no `fails` row, error rides in the report
```

### Buffered sinks (bounded retry queue)

`BufferedSink.new(sink, QueueConfig)` wraps any concrete sink behind
an in-memory queue bounded by entry count (`capacity`, default
2048), aggregate encoded bytes (`max_queue_bytes`, default 16 MiB),
and per-record bytes (`max_record_bytes`, default 64 KiB). Admission
overflow drops the record with a recorded `Permanent` failure —
never blocks the caller.

Delivery is synchronous at drain points (`flush()`, `shutdown()`,
or automatically when `batch_size` entries queue up). Each record
is attempted up to `max_attempts` times in total, retrying **only**
known-unapplied `Transient` failures; waits follow
`neotales.retry` decorrelated jitter (bounds in `QueueConfig`) and
are *recorded* (`buffered_waits_ms()`) rather than slept, so drains
never block on wall-clock time. A record that ultimately fails is
isolated in `buffered_failures()` (poison pill) and never blocks its
neighbours; `Uncertain` outcomes are never retried. Retained
failure/wait diagnostics are bounded rings (`MAX_BUFFERED_FAILURES`
= 128, `MAX_BUFFERED_WAITS_MS` = 256, most-recent kept) with exact
lifetime counters (`failure_count()`); drain them with
`drain_buffered_failures()` or drop them with
`clear_buffered_diagnostics()` (also on `AuditPipeline`) so a
sustained outage cannot OOM the process.

## Hash chain

`HashChainSink` seals records into a SHA-256 chain over canonical
sorted-key JSON: `SHA256("vaelx-audit/chain-hash/v1" || NUL ||
canonical)`, hex lowercase, starting from `GENESIS_CHAIN_HASH`
(64 zeroes). The digest links `prev_hash` and strips any
`chain_prev_hash`/`chain_hash` metadata keys before hashing, so a
sealed record re-verifies.

`append(record)` mutates the record with both chain keys in
`metadata` **only on confirmed success**:

- inner sink `Ok` — head advances, count increments, record sealed.
- `Permanent`/`Transient`/`Validation` — head unchanged (retry-safe).
- `Uncertain` — chain enters `ChainState.Halted`; further appends
  fail `Halted` until `reconcile(confirmed_head, confirmed_count)`
  installs an externally verified head.

`verify_chain(records, genesis)`, `verify_chain_head(...)`, and
`verify_chain_with_head(records, genesis, head, count)` (the last
also detects tail truncation against a trusted head) check stored
records. Golden vectors are pinned in the tests.

## Database sink

`DbAuditSink` writes the 18-column record shape through whatever
`neotales.db.Db` layer is provided, with dialect placeholders and
quoted identifiers (optional schema qualification on
PostgreSQL/MSSQL). It **never runs DDL implicitly** — apply the
migration first:

```blood
let spec = neotales.audit.AuditMigrationSpec.new("vaelx_audit")?
let runner = neotales.db.MigrationRunner.with_config(.Sqlite, spec.config())?
runner.apply_modules([spec.module()?])?
let sink = neotales.audit.DbAuditSink.new("vaelx_audit")?
sink.write_record(record)?
```

`AuditMigrationSpec.module()` returns a `neotales.db.MigrationModule`
(`"vaelx_audit"`, fingerprint `"vaelx-audit/v1/vaelx_audit"`, one
`"0001"` migration carrying every dialect branch via `DialectSql`);
`spec.config()` is the matching `MigrationConfig` (spec ledger,
module ledgers on). Table names are capped at 49 bytes and ledgers
at 55 bytes so derived index/trigger and `{ledger}_modules`/`_meta`
names stay within 63 bytes everywhere.

| Dialect | Runtime write/query | Append-only triggers |
| --- | --- | --- |
| SQLite, libSQL | yes | `RAISE(ABORT)` |
| PostgreSQL | yes | exception function |
| MySQL | yes | `SIGNAL SQLSTATE '45000'` |
| MSSQL | yes | `RAISERROR` + rollback |
| ClickHouse, D1 | **no — `Unsupported`, DDL only** | none |

Stored rows are decoded strictly: bad IDs/outcomes, out-of-range
trace flags, malformed or non-object JSON fail `Validation`, and
the decoded record is then fully `validate()`d, so tampered or
directly-inserted rows (blank/oversized fields, invalid W3C IDs,
NULs, CR/LF in `trace_state`, oversized payloads) are rejected
instead of returning partial records. `write_batch` is
**non-atomic** on the DB sink (validate-all, then insert in order
with one shared INSERT; rows before a failure stay committed —
`MemorySink`/`LogSink` batches are atomic). DB write failures
narrow by delivery safety (constraint -> `Permanent`, post-send
connection drop -> `Uncertain` so a hash chain halts and the write
is never blind-retried, `SQLITE_BUSY` lock contention ->
`Transient`, unsupported dialect -> `Unsupported`; all messages
are `DbError.describe_redacted()` only, never raw server text).
Read failures (`get_by_id`/`query_sink`/`all_records`) narrow via
`AuditError.from_db_read`, where connection failures are
`Transient`. Exact-match SQL filters use binary collation
(PostgreSQL `C`, MySQL `utf8mb4_bin`, MSSQL `Latin1_General_BIN2`)
to match `MemorySink` semantics. Note `query_sink`'s cursor fetch,
`COUNT(*)`, and page `SELECT` are not snapshot-isolated, so
concurrent inserts can drift `total`.

## Queries

`AuditQuery` filters by `tenant_id`, `user_id`, `name`, `outcome`,
`since_unix` (inclusive) / `until_unix` (exclusive, Unix ns), with
`limit` clamped to 1..=1000 (default 50) and a `cursor` (previous
page's last record ID; unknown cursors fail `Validation`). Results
are newest-first (`timestamp DESC, id DESC`); `AuditPage` carries
`total` and `next_cursor`. The memory sink runs the shared in-memory
step (`query_records`); the DB sink pushes the same filters,
cursor keyset, ordering, and `LIMIT` into SQL (with a `COUNT(*)` for
`total`), so querying a large append-only table never loads it whole.

## Errors

`AuditError` is delivery-safety classified: `Permanent` (known
unapplied), `Transient` (known unapplied, retryable), `Uncertain`
(outcome unknown — reconcile, don't blind-retry), `Halted`
(chain awaiting reconciliation), `Closed`, `Validation`,
`Unsupported`, `Db`. Helpers: `kind()`, `describe()`, `is_retryable()`,
`is_outcome_unknown()`, `from_db(err)` / `from_db_read(err)`.

## Testing (zero sockets)

Everything runs in-process: `AuditSink.Memory` /
`neotales.db.Db.Memory(...)` canned layers for wiring tests, and a
real `SqliteDb(SqliteConfig.in_memory())` for storage behaviour:

```blood
test "audit round trip" {
    provide { std.sys.MemFs, std.sys.Clock.Fixed,
              neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()) } {
        let spec = neotales.audit.AuditMigrationSpec.new("vaelx_audit")?
        neotales.db.MigrationRunner.with_config(.Sqlite, spec.config())?.apply_modules([spec.module()?])?
        let sink = neotales.audit.DbAuditSink.new("vaelx_audit")?
        sink.write_record(record)?
        assert sink.get_by_id(record.id_text())?.is_some()
    }
}
```

Run the suite with `blood test lib/audit/`.
