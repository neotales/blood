# neotales.db.clickhouse

ClickHouse support for the unified `neotales.db.Db` service, with value conversion, schema DDL, and migration helpers.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/clickhouse --name neotales.db.clickhouse
```

## What you can do

**Provide ClickHouse as the `Db` service.** 🖱️ Schema builder statements use the ClickHouse dialect. Migrations from `neotales.db` run on this provider without changes.

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    assert neotales.db.Db.dialect() == .Clickhouse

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
}
```

`ClickhouseDb` uses plaintext HTTP. Connect only to loopback or a trusted network.

**Query with compiled statements.** 🔎 Build the select once, then run it against the wired `Db` layer.

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    let found = neotales.db.query_compiled(
        neotales.db.clickhouse.select("items").where_eq("id", neotales.db.Value.int(1i64)).build()?)?
    assert found.rows[0].clone().get_str("name")? == "widget"
}
```

**Apply and roll back migrations.** 🧭 `migration_runner()` wraps the provider migration helpers.

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
let migration = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_items",
    up_sql: "CREATE TABLE items (id Int64) ENGINE = MergeTree() ORDER BY id;",
    down_sql: "DROP TABLE items;",
})
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    let runner = neotales.db.clickhouse.migration_runner()
    runner.ensure_table()?
    runner.apply_all([migration])?
    runner.rollback([migration], 1u64)?
}
```

## Licence

[MIT](../../../LICENSE.md)
