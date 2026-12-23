# neotales.db.clickhouse

ClickHouse support for `neotales.db`: value/row/result/error
conversion between `neotales.db` and `neotales.clickhouse`, the
`ClickhouseDb` provider layer for the unified `Db` service, and
ClickHouse-flavoured fluent-builder/migration helpers. Depends on
`neotales.db` and `neotales.clickhouse`.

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
time, so every `neotales.db.Value` variant binds cleanly.
`execute` reports written rows from ClickHouse's summary header
as `rows_affected`. The helpers `select` / `insert_into` /
`delete_from`, `migration_runner()`, and
`migration_table_sql()` are pre-bound to `.Clickhouse`. There is
no `update` helper: ClickHouse does not support standard SQL
`UPDATE ... SET ...` (updates use `ALTER TABLE ... UPDATE`).

## Conversions

- `to_clickhouse_value`: `Text` → `Str`, `Blob` → `Bytes`,
  the rest carry over.
- `from_clickhouse_value`: `UInt(n)` → `Int(n)` (failing with
  `TypeMismatch` when `n` exceeds `i64::MAX`), `Bytes` → `Blob`,
  the rest carry over.
- `from_clickhouse_row` / `from_clickhouse_result`: parallel
  column names and converted values; `rows_affected` is the
  server row count when present, else the returned row count.
- `from_clickhouse_error`: maps onto the `DbError` taxonomy
  (`Server` → `Query` with the exception code, `Protocol` →
  `Query`, `Connection` → `Connection`, ...). Passwords never
  appear in any message.

## Tests

```sh
blood test lib/db/clickhouse
```

Unit tests pin the conversions, the fluent builders for
`.Clickhouse`, `migration_table_sql()`, and `MigrationRunner`
planning/status against a canned `Db.Memory` layer. A live test
(gated on `neotales.test_containers_lite.is_available()`) starts
`clickhouse/clickhouse-server:24.8-alpine` via `clickhouse_request`,
then exercises `provide { ClickhouseDb(cfg) }`, schema-builder
DDL, fluent insert/select/delete, and the full migration cycle
(`ensure_table`, `apply_all`, `applied`, `status`, `rollback`) on
the live server.
