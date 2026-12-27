# neotales.db.mssql

Adapt the MSSQL client to the shared neotales.db service API.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/mssql --name neotales.db.mssql
```

No FFI; depends on neotales.db and neotales.mssql.

## What you can do

- 🗄️ Run database operations through the MSSQL adapter.
- 🔄 Convert shared database values and results to MSSQL types.

## Example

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

This is an autocommit layer, not a transaction API. Use `neotales.mssql.MssqlConnection` directly for explicit transactions. Remote plaintext connections fail closed unless explicitly allowed by the MSSQL config.

## Licence

Licensed under [MIT](../../../LICENSE.md).
