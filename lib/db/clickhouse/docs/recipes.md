# neotales.db.clickhouse recipes

Back to the [README](../README.md). See also the [reference](reference.md). The wire client itself is documented in `neotales.clickhouse`.

## Provide the service over direct networking

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
    .with_credentials("blood", "bloodpass")
    .with_database("blooddb")
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    assert neotales.db.Db.dialect() == .Clickhouse
    assert neotales.db.clickhouse.dialect() == .Clickhouse
    let rows = neotales.db.Db.query("SELECT name FROM items WHERE id = ?", [
        neotales.db.Value.int(1i64),
    ])?
    assert rows.rows[0u64].clone().get_str("name")? == "widget"
}
```

Direct client methods accept IP-literal hosts and localhost. For a hostname, provide the transport layer instead (see the next recipe) and use `ClickhouseDbWithTransport`, which needs `neotales.clickhouse.ClickhouseTransport` (for example `ClickhouseTransport.Tcp("db.internal:8123")`, which resolves through `std.sys.Dns`).

## Provide the service over a transport

```blood
provide { std.sys.Host, neotales.clickhouse.ClickhouseTransport.Tcp("db.internal:8123"), neotales.db.clickhouse.ClickhouseDbWithTransport(cfg) } {
    let found = neotales.db.Db.query("SELECT name FROM items WHERE id = ?", [
        neotales.db.Value.int(1i64),
    ])?
}
```

## Build DDL and inserts with the dialect-fixed builders

```blood
provide { std.sys.Host, neotales.db.clickhouse.ClickhouseDb(cfg) } {
    for stmt in neotales.db.SchemaBuilder.new()
        .create_table(neotales.db.TableBuilder.new("items").id().string("name"))
        .build()
        .statements(.Clickhouse)? {
        neotales.db.Db.execute(stmt, [])?
    }

    let ins = neotales.db.clickhouse.insert_into("items", ["id", "name"])
        .row([neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])
        .build()?
    neotales.db.execute_compiled(ins)?

    let deleted = neotales.db.clickhouse.delete_from("items")
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(deleted)?
}
```

ClickHouse mutations are asynchronous on the server. For a delete that must be visible before the next statement, that is server behavior to account for in the SQL itself (for example a synchronous mutation setting in the statement), not something this adapter hides.

## Run migrations

```blood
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
    let statuses = runner.status([migration])?
    runner.rollback([migration], 1u64)?
}
```

`neotales.db.clickhouse.migration_table_sql()` returns the ClickHouse ledger DDL. Statements built with `SchemaBuilder` are dialect-specific: a ClickHouse plan must be rendered with `.Clickhouse`, because engines and ordering keys have no analogue in the shared builder.

## Convert values and errors manually

Use these when you are wiring the standalone `neotales.clickhouse` client into your own code instead of using the layer.

```blood
let sent = neotales.db.clickhouse.into_clickhouse_value(neotales.db.Value.int(1i64))
let back = neotales.db.clickhouse.into_db_value(sent)?
let result = neotales.db.clickhouse.into_db_result(client_result)?
let row = neotales.db.clickhouse.into_db_row(client_row)?
let err = neotales.db.clickhouse.from_clickhouse_error(client_error)
```

Borrowing forms (`to_clickhouse_value`, `from_clickhouse_value`, `from_clickhouse_result`, `from_clickhouse_row`) copy text and blob payloads once; the `into_*` twins move them. `is_connection_server_code(code)` reports whether a ClickHouse server exception code is a connection-class code.

## Handle errors

Client failures map onto `DbError` by class: connection failures (including the fail-closed TLS config) become `DbError.Connection`, server exceptions become `DbError.Query` with the exception code and message, and invalid configs become `DbError.InvalidConfig`. Match on the variant.

```blood
let tag = try {
    neotales.db.Db.query("SELECT * FROM missing_table", [])?
    "ran"
} catch {
    neotales.db.DbError.Query { .. } => "query",
    neotales.db.DbError.Connection { .. } => "connection",
    _ => ?,
}
```
