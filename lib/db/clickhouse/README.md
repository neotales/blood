# neotales.db.clickhouse

ClickHouse support for the unified `neotales.db.Db` service, with value conversion, schema DDL, and migration helpers.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/clickhouse --name neotales.db.clickhouse
```

`ClickhouseDb` uses plaintext HTTP. Connect only to loopback or a trusted network: a `tls == true` config fails closed with a connection error instead of downgrading.

## What you can do

**Provide ClickHouse as the `Db` service.** 🖱️ `ClickhouseDb` needs `std.sys.Net` (plus `std.sys.Host` at the call site in these examples). Schema builder statements use the ClickHouse dialect: `?` placeholders and backtick quoting. The client rewrites each `?` to a typed `{pN:Type}` parameter at bind time, so integer, float, boolean, and string values bind cleanly.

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

**Query with compiled statements.** 🔎 The adapter builder aliases (`select`, `insert_into`, `delete_from`) fix the dialect to ClickHouse, so call sites do not repeat `.Clickhouse`.

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    let found = neotales.db.query_compiled(
        neotales.db.clickhouse.select("items").where_eq("id", neotales.db.Value.int(1i64)).build()?)?
    assert found.rows[0u64].clone().get_str("name")? == "widget"
}
```

**Parse a URL into a config.** 🔗 `config_from_url` converts a ClickHouse URL through `ClickhouseUrl.parse(...).to_config()` and maps failures onto `DbError`. A TLS URL parses, and the plaintext layer then fails closed on it.

```blood
let cfg = neotales.db.clickhouse.config_from_url("http://default:bloodpass@127.0.0.1:8123/blooddb")?
```

**Apply and roll back migrations.** 🧭 `migration_runner()` returns a `MigrationRunner` fixed to the ClickHouse dialect. ClickHouse DDL in migration SQL is explicit, including the engine clause.

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
let migration = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_items",
    up_sql: "CREATE TABLE items (id Int64, name String) ENGINE = MergeTree() ORDER BY id;",
    down_sql: "DROP TABLE items;",
})
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    let runner = neotales.db.clickhouse.migration_runner()
    runner.ensure_table()?
    runner.apply_all([migration])?
    runner.rollback([migration], 1u64)?
}
```

**Convert values explicitly when you need the client types.** 🔄 `to_clickhouse_value` and `from_clickhouse_value` convert between `neotales.db.Value` and `neotales.clickhouse.ClickhouseValue` (with owned `into_clickhouse_value` and `into_db_value` twins), and `from_clickhouse_error` maps client errors onto `DbError`.

```blood
let sent = neotales.db.clickhouse.to_clickhouse_value(neotales.db.Value.text("widget"))
let back = neotales.db.clickhouse.from_clickhouse_value(sent)?
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
