# neotales.db.mssql

Thin `neotales.db` adapter over the standalone `neotales.mssql`
TDS 7.4 client. All wire protocol, connection, and pooling logic
lives in `neotales.mssql` (which does not depend on
`neotales.db`); this package only translates values, rows,
results, and errors between the two type systems and provides
the `neotales.db.Db` service layer for SQL Server.

> **Scope:** the adapter is exercised end-to-end against a real
> `mcr.microsoft.com/mssql/server:2022-latest` container:
> `Db.execute`/`Db.query`, parameterized CRUD over every value
> type through `sp_executesql`, the fluent `neotales.db` query
> builders compiled for `Dialect.Mssql`, constraint-violation
> error mapping, and `MigrationRunner.new(.Mssql)` apply/
> idempotent-re-run/rollback. Encryption modes `On`/`Strict`
> fail closed in `neotales.mssql` (no TLS yet) — see that
> package's README.

## Install

```blood
Package {
    name: "neotales.db.mssql"
    deps: [Dep { name: "neotales.db" }, Dep { name: "neotales.mssql" }]
}
```

## The `Db.Mssql` layer

```blood
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    assert neotales.db.Db.dialect() == neotales.db.Dialect.Mssql
    neotales.db.execute("CREATE TABLE t (id INT PRIMARY KEY, name NVARCHAR(100) NULL)", [])?
    neotales.db.execute("INSERT INTO t (id, name) VALUES (@p1, @p2)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])?
    let rows = neotales.db.query("SELECT name FROM t WHERE id = @p1",
        [neotales.db.Value.int(1i64)])?
    assert rows.rows[0].clone().get_str("name")? == "widget"
}
```

`Db.Mssql(cfg)` takes a `neotales.mssql.MssqlConfig`. Like the
SQLite layer, the connection is checked out of a one-slot
channel per statement and returned afterwards; it is closed
when the `provide` block exits. A failed statement leaves the
layer usable only when the failure is a drained server SQL
error below severity 20 (a syntax error, constraint violation,
missing object, ...): a poisoned, closed, fatal
(`severity >= 20` / auth / transport-code), or
still-in-transaction connection is closed and discarded, the
slot is refilled empty, and the next statement transparently
reconnects instead of deadlocking or inheriting a poisoned
byte stream. This is an autocommit layer — there is no `TxDb`
layer and manual `BEGIN`/`COMMIT` SQL is not a transaction API
(a statement that leaves a transaction open gets its
connection discarded and rolled back by the close; use a raw
`neotales.mssql.MssqlConnection` with `begin`/`commit`/
`rollback` for transactions). Every (re)connect normalizes the
session (`SET IMPLICIT_TRANSACTIONS OFF; SET NOCOUNT OFF; SET
TRANSACTION ISOLATION LEVEL READ COMMITTED;`) and verifies
`@@OPTIONS`, so `rows_affected` stays accurate even on servers
whose login defaults differ. Parameterless statements go over
`SQL_BATCH`; statements with parameters go over
`sp_executesql` with `@p1..@pN` bindings. The layer reports
`Dialect.Mssql` (`@p1..@pN` placeholders, `[ident]` quoting)
from `dialect()`.

Validation runs before the connection is touched: non-finite
floats and NUL bytes (in SQL text or text parameters) fail
with `TypeMismatch`, and placeholder arity is exact (`@pN`
must have a parameter, every parameter must be used, `@p0` is
invalid) with `InvalidConfig`. `@P1` spellings are normalised
to the lowercase `@p1` the wire declares, so they also work on
case-sensitive (`_CS_`) / binary (`_BIN2`) collations.
`Value.Null` binds as `NVARCHAR(MAX)` (no typed-null variant):
inserting it into a `VARBINARY`/`INT`/`BIT` column fails on
the server (error 257) — pass a typed default or
`CAST(NULL AS ...)` for those columns. Inherited
`neotales.mssql` constraints apply: hosts are IP literals,
plaintext to a non-loopback host fails closed unless
`allow_remote_plaintext` is opted into, and connect/I/O are
time-bounded by the config timeouts. The layer slot retains
the config for reconnects (as `MssqlPool` does); the live
connection's own password copy is zeroized after `LOGIN7` by
`neotales.mssql`.

For callers who want the raw client instead of the service,
`neotales.mssql.MssqlConnection` and `MssqlPool` are available
directly from the `neotales.mssql` package.

## Conversions

- `to_tds_value(neotales.db.Value) -> neotales.mssql.TdsValue`,
  `from_tds_value(...) -> neotales.db.Value`, and
  `params_to_tds(Vec<Value>) -> Vec<TdsValue>` — the variants
  line up one-to-one (`Null`, `Bool`, `Int`, `Float`, `Text`,
  `Blob`), so conversion is a pure relabelling that moves
  payloads instead of cloning them.
- `to_db_row(neotales.mssql.MssqlRow) -> neotales.db.Row`
- `to_db_result(neotales.mssql.MssqlResult) ->
  neotales.db.QueryResult` (preserves `rows_affected`)
- `to_db_error(neotales.mssql.MssqlError) ->
  neotales.db.DbError`:
  - server errors **515** (NOT NULL), **2627** (PK/unique),
    **2601** (unique index), and **547** (FK/check) →
    `ConstraintViolation`
  - server errors with `severity >= 20`, the auth codes
    (**18456**, **4060**, **18452**, **18470**, **18487**,
    **18488**, **40532**, **40615**), and the transport-drop
    codes (**20**, **64**, **233**, **10053**, **10054**,
    **10060**, **40143**, **40627**) → `Connection`
  - other server errors → `Query`. Every server message is
    redacted to exactly `"sql server error <number>"` (no
    diagnostic text after the number; that wording is what
    `neotales.db.is_missing_table_error` matches for 208)
  - `InvalidConfig`, `TypeMismatch`, `NotFound` carry over;
    wire `Protocol` and `Connection` failures become
    `Connection`
  - `error_poisons_connection` / `is_connection_error_number` /
    `is_constraint_violation_number` expose the same
    classification; `validate_statement` / `validate_params`
    expose the pre-dispatch validation; `config_from_url`
    parses a `mssql://` URL into a config (mirroring
    `neotales.db.mysql`)

  Decoded values follow `neotales.mssql`: `DECIMAL`/`MONEY`
  arrive as exact decimal text, `DATE`/`TIME`/`DATETIME2`/
  `DATETIMEOFFSET`/`datetime` as ISO-8601 text, GUIDs as
  dashed-hex text, and single-byte character columns as strict
  UTF-8 when valid, else Windows-1252 (other codepage
  collations are not transcoded).

  Server messages never contain the login password, and config
  descriptions/errors in both packages redact it, so mapping
  preserves redaction end to end.

## Fluent builders & migrations

```blood
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    let inserted = neotales.db.mssql.insert_builder("items", ["id", "name"])
        .row([neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])
        .build()?
    neotales.db.execute_compiled(inserted)?

    let found = neotales.db.mssql.select_builder("items")
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    let rows = neotales.db.query_compiled(found)?

    let runner = neotales.db.mssql.migration_runner()
    // equivalently: neotales.db.MigrationRunner.new(.Mssql)
    runner.apply_all(migrations)?
}
```

Convenience constructors `select_builder`, `insert_builder`,
`update_builder`, `delete_builder`, `migration_runner()`,
`dialect()`, and `migration_table_sql()` all target
`Dialect.Mssql`. Note SQL Server has no `RETURNING` clause:
requesting `.returning(...)` in a builder for this dialect
fails `build()` with `DbError.UnsupportedDialect` (it does not
silently compile without it). `MigrationRunner`
manages the `[dbo].[_neotales_migrations]` bookkeeping table
(created via an `OBJECT_ID` guard) and records
`applied_order` as `BIGINT`; the generic runner code in
`neotales.db` is reused unchanged.

## Tests

```sh
blood test lib/db/mssql
```

Unit tests pin the `Value` ↔ `TdsValue` round-trip for every
variant, row/result conversion, error mapping (including
515/2627/2601/547 constraint violations, the auth and
transport `Connection` codes, fatal severity >= 20, `Protocol`
→ `Connection`, poison classification, and password
redaction), statement validation (non-finite floats, NUL
bytes, exact `@pN` arity, `@P1`→`@p1` normalisation outside
literals/comments/identifiers), `config_from_url`,
fluent-builder compilation for `Dialect.Mssql` (`[items]`,
`@p1..@pN`), the `Db.Mssql` wiring against a dead loopback
port (clean `Connection`, no hang), and the migration runner
against a mock `Dialect.Mssql` `Db`. The live suite
(`src/db_mssql_live_tests.blood`) starts one SQL Server 2022
container via `neotales.test_containers_lite.mssql_request` —
gated on `is_available()`, always `defer container.stop()` —
provides `Db.Mssql`, and exercises `Db.execute`/`Db.query`,
`execute_compiled`/`query_compiled`, constraint and SQL error
mapping with layer recovery, and `MigrationRunner.new(.Mssql)`
apply/status/idempotent-re-run/rollback (including verifying
rolled-back DDL really disappeared).
