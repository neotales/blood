# neotales.db.mssql

Adapts the MSSQL client to the shared `neotales.db` service API.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/mssql --name neotales.db.mssql
```

This is an autocommit layer, not a transaction API: use `neotales.mssql.MssqlConnection` directly for explicit transactions. Remote plaintext connections fail closed unless the MSSQL config allows them with `with_allow_remote_plaintext(true)`.

## What you can do

**Run database operations through the `Db` service.** 🗄️ `Db.Mssql` needs `std.sys.Net`. Parameters use `@p1`, `@p2`, and so on, and bind through `sp_executesql` in the underlying client.

```blood
let cfg = neotales.mssql.MssqlConfig
    .for_database("sa", "127.0.0.1", 1433u64, "master")
    .with_password("BloodTest123!")
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    assert neotales.db.Db.dialect() == .Mssql
    neotales.db.execute("CREATE TABLE t (id INT PRIMARY KEY, name NVARCHAR(100) NULL)", [])?
    neotales.db.execute("INSERT INTO t (id, name) VALUES (@p1, @p2)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])?
    let rows = neotales.db.query("SELECT name FROM t WHERE id = @p1",
        [neotales.db.Value.int(1i64)])?
    assert rows.rows[0u64].clone().get_str("name")? == "widget"
}
```

**Build statements with the dialect-fixed aliases.** 🧱 `select_builder`, `insert_builder`, `update_builder`, and `delete_builder` fix the dialect to `.Mssql`.

```blood
let found = neotales.db.query_compiled(
    neotales.db.mssql.select_builder("t").where_eq("id", neotales.db.Value.int(1i64)).build()?)?
let inserted = neotales.db.mssql.insert_builder("t", ["id", "name"])
    .row([neotales.db.Value.int(2i64), neotales.db.Value.text("gadget")])
    .build()?
neotales.db.execute_compiled(inserted)?
```

**Convert values explicitly.** 🔄 `to_tds_value` and `from_tds_value` relabel `Value`s as `TdsValue`s without copying payloads. `Null` binds as `NVARCHAR(MAX)`, so binding it into an `INT` or `VARBINARY` column fails on the server: pass `CAST(NULL AS ...)` in SQL for those columns.

```blood
let sent = neotales.db.mssql.params_to_tds([neotales.db.Value.text("widget")])
let row = neotales.db.mssql.to_db_row(mssql_row)
let err = neotales.db.mssql.to_db_error(mssql_error)
```

**Apply migrations.** 🧭 `migration_runner()` fixes the runner to `.Mssql`. The adapter splits `GO`-separated legacy batches through `neotales.db.split_mssql_batches` when rendering migration scripts for this dialect.

```blood
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    neotales.db.mssql.migration_runner().apply_all(migrations)?
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
