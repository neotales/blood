# neotales.db.clickhouse

ClickHouse support for `neotales.db`: value/row/result/error
conversion between `neotales.db` and `neotales.clickhouse`, the
`ClickhouseDb` / `ClickhouseDbWithTransport` provider layers for
the unified `Db` service, and ClickHouse-flavoured
fluent-builder/migration helpers. Depends on `neotales.db` and
`neotales.clickhouse`.

## Install

```blood
Package {
    name: "neotales.db.clickhouse"
    deps: [
        Dep { name: "neotales.db" }
        Dep { name: "neotales.clickhouse" }
    ]
}
```

## Usage

```blood
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    assert neotales.db.Db.dialect() == .Clickhouse

    // Schema-builder DDL (MergeTree + ORDER BY included).
    let plan = neotales.db.SchemaBuilder.new()
        .create_table(neotales.db.TableBuilder.new("items").id().string("name"))
        .build()
    for stmt in plan.statements(.Clickhouse)? {
        neotales.db.Db.execute(stmt, [])?
    }

    let ins = neotales.db.clickhouse.insert_into("items", ["id", "name"])
        .row([neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])
        .build()?
    neotales.db.execute_compiled(ins)?

    let found = neotales.db.query_compiled(
        neotales.db.clickhouse.select("items").where_eq("id", neotales.db.Value.int(1i64)).build()?)?
    assert found.rows[0].clone().get_str("name")? == "widget"

    // Migrations run unchanged on the ClickHouse dialect.
    let runner = neotales.db.clickhouse.migration_runner()
    runner.ensure_table()?
    runner.apply_all([migration])?
    runner.rollback([migration], 1u64)?
}
```

The dialect's `?` placeholders are rewritten by
`neotales.clickhouse` to typed `{pN:Type}` parameters at bind
time. Binding is *not* unconditional — see the value limits
under [Conversions](#conversions). `execute` reports written
rows from ClickHouse's summary header as `rows_affected`, which
is `0` for DDL and may be `0` for lightweight `DELETE`/mutations
even when rows changed; do not rely on it for those statements
(`query` reports the returned row count instead). Both layers
reject unquoted SQL-body `SETTINGS ...` clauses before
forwarding (they would override the client's forced
`mutations_sync=1` / `lightweight_deletes_sync=2` /
`async_insert=0`; quoted `'SETTINGS'` data is fine, and engine
`SETTINGS (...)` on `CREATE TABLE` is rejected too — use
`ClickhouseConfig` settings). The helpers `select` /
`insert_into` / `delete_from`, `dialect()`, `config_from_url()`,
`migration_runner()`, and `migration_table_sql()` are
pre-bound to `.Clickhouse`. There is no `update` helper in this
package: on the tested server (24.8) updates are
`ALTER TABLE ... UPDATE` mutations. A filtered lightweight
`UPDATE` built via `neotales.db.update(.Clickhouse, ...)` is
valid ClickHouse SQL on servers that support it (see the
`neotales.db` docs), but this package neither provides a helper
for it nor exercises it live — send it as raw SQL at your own
risk (`RETURNING` is not supported on this dialect).

`ClickhouseDb` dials directly and accepts only IP-literal hosts
and `localhost` (no DNS). For DNS hostnames — or socket-free
unit tests — use the transport-backed layer, which rides the
provided `neotales.clickhouse.ClickhouseTransport` (parity with
`Db.D1WithTransport`):

```blood
provide {
    neotales.clickhouse.ClickhouseTransport.Tcp("clickhouse.internal:8123"),
    neotales.db.clickhouse.ClickhouseDbWithTransport(cfg),
} {
    neotales.db.Db.query("SELECT 1", [])?
}
```

## Conversions

- `to_clickhouse_value` / `into_clickhouse_value` (owned twin):
  `Text` → `Str`, `Blob` → `Bytes`, the rest carry over.
  Limits at bind time (in `neotales.clickhouse`): a non-UTF-8
  `Blob` fails with `TypeMismatch` (`Bytes` binds as `String`),
  a non-finite `Float` (`NaN`/`±Inf`) fails with `TypeMismatch`,
  and `Null` binds as `Nullable(String)` — it only lands in a
  `Nullable(...)` column, while `TableBuilder` creates
  non-nullable columns.
- `from_clickhouse_value` / `into_db_value` (owned twin):
  `UInt(n)` → `Int(n)` (failing with `TypeMismatch` when `n`
  exceeds `i64::MAX`), `Bytes` → `Blob`, the rest carry over.
  In practice `query` results never contain `Bytes`: the
  `JSONCompact` decoder emits `Str` for `String`/`FixedString`,
  so a `Blob` written to ClickHouse reads back as `Text`
  (`Row.get_blob` then fails with `TypeMismatch`). Wide integers
  (`Int128`/`UInt256`/…) outside the 64-bit range also fall back
  to `Text` in the core decoder.
- `from_clickhouse_row` / `into_db_row` (owned twin): parallel
  column names and converted values via `Row.try_new`. A row
  whose value count disagrees with its column count fails with
  `TypeMismatch` (no `NULL` padding, no truncation), and
  duplicate column names fail the same way.
- `from_clickhouse_result` / `into_db_result` (owned twin):
  `rows_affected` is the server row count when present, else
  the returned row count. The owned twins move payloads instead
  of cloning (the layers use them for results).
- `from_clickhouse_error`: maps onto the `DbError` taxonomy.
  Server exception text is never forwarded (it can embed SQL
  fragments and parameter values): `Server` → code-only
  `"clickhouse server error <code>"` as `Query`, except auth /
  network / timeout codes `497`, `516`, `209`, `210`, `159`,
  which map to `Connection`. Code `60` (unknown table) is the
  one deliberate exception, mirroring PostgreSQL's sanitized
  `42P01` shape: the message is rebuilt as
  `"clickhouse server error 60: Table <name> doesn't exist"`
  from the validated final-segment table name only, because
  `neotales.db.is_missing_table_error` recognizes a missing
  migration ledger from exactly that shape. `Protocol` →
  `Query`; the other variants keep their kind. Passwords never
  appear in any message.

## Caveats

- **Plaintext only.** There is no TLS yet: a `tls == true`
  config fails closed with `Connection` when a layer is built.
  Plaintext HTTP sends the `X-ClickHouse-Key` password header
  unencrypted, so use `ClickhouseDb`/`ClickhouseDbWithTransport`
  only against loopback or a trusted network (or behind a local
  TLS-terminating proxy) — never across an untrusted link.
- **No transactions.** ClickHouse has no interactive
  multi-statement transactions, and neither layer provides a
  `TxDb`. Migrations are therefore non-atomic: the ledger is a
  plain `MergeTree()` table with no primary-key uniqueness and
  no migration lock (`migration_lock_sql(.Clickhouse)` is
  `.None`), DDL and the ledger write are separate statements,
  and there is no dirty-marker recovery. Run migrations from a
  single runner at a time.
- **Hosts.** `ClickhouseDb` accepts IP literals and `localhost`
  only; use `ClickhouseDbWithTransport` over
  `ClickhouseTransport.Tcp` for DNS hostnames.
- **Waiting.** The underlying TCP transport in
  `neotales.clickhouse` polls its socket without `std.sys.Poll`,
  so a slow or stalled request can burn CPU until its timeout —
  keep timeouts proportionate on shared hosts.

## Tests

```sh
blood test lib/db/clickhouse
```

Unit tests pin the conversions (including row-shape failures),
error redaction and code mapping, the `SETTINGS` rejection, both
layers over a scripted `ClickhouseTransport.Fixture` (query,
execute counts, sanitized code-`60` migration planning),
`dialect()`/`config_from_url()`, the fluent builders for
`.Clickhouse`, `migration_table_sql()`, and `MigrationRunner`
planning/status against a canned `Db.Memory` layer. A live test
(gated on `neotales.test_containers_lite.is_available()`) starts
`clickhouse/clickhouse-server:24.8-alpine` via `clickhouse_request`,
then exercises `provide { ClickhouseDb(cfg) }`, schema-builder
DDL, fluent insert/select/delete, and the full migration cycle
(`ensure_table`, `apply_all`, `applied`, `status`, `rollback`) on
the live server. Note the live test passes *vacuously* when
Docker is unavailable (it only asserts the harness is
unavailable): run `blood test lib/db/clickhouse` where Docker is
present to exercise the server path.
