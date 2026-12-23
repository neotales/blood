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
channel per statement and returned afterwards, so a failed
statement leaves the layer usable; it is closed when the
`provide` block exits. Parameterless statements go over
`SQL_BATCH`; statements with parameters go over
`sp_executesql` with `@p1..@pN` bindings. The layer reports
`Dialect.Mssql` (`@p1..@pN` placeholders, `[ident]` quoting)
from `dialect()`.

For callers who want the raw client instead of the service,
`neotales.mssql.MssqlConnection` and `MssqlPool` are available
directly from the `neotales.mssql` package.

## Conversions

- `to_tds_value(neotales.db.Value) -> neotales.mssql.TdsValue`
  and `from_tds_value(...) -> neotales.db.Value` — the variants
  line up one-to-one (`Null`, `Bool`, `Int`, `Float`, `Text`,
  `Blob`), so conversion is a pure relabelling.
- `to_db_row(neotales.mssql.MssqlRow) -> neotales.db.Row`
- `to_db_result(neotales.mssql.MssqlResult) ->
  neotales.db.QueryResult` (preserves `rows_affected`)
- `to_db_error(neotales.mssql.MssqlError) ->
  neotales.db.DbError`:
  - server errors **2627** (PK/unique), **2601** (unique index),
    and **547** (FK/check) → `ConstraintViolation`
  - server login failure **18456** → `Connection`
  - other server errors → `Query` (message prefixed with the
    server error number)
  - `Connection`, `InvalidConfig`, `TypeMismatch`, `NotFound`
    carry over; wire `Protocol` failures become `Query`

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
`Dialect.Mssql`. Note SQL Server has no `RETURNING` clause, so
builders compile without it on this dialect. `MigrationRunner`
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
2627/2601/547 constraint violations and password redaction),
fluent-builder compilation for `Dialect.Mssql` (`[items]`,
`@p1..@pN`), and the migration runner against a mock
`Dialect.Mssql` `Db`. The live suite
(`src/db_mssql_live_tests.blood`) starts one SQL Server 2022
container via `neotales.test_containers_lite.mssql_request` —
gated on `is_available()`, always `defer container.stop()` —
provides `Db.Mssql`, and exercises `Db.execute`/`Db.query`,
`execute_compiled`/`query_compiled`, constraint and SQL error
mapping with layer recovery, and `MigrationRunner.new(.Mssql)`
apply/status/idempotent-re-run/rollback (including verifying
rolled-back DDL really disappeared).
