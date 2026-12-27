# neotales.db.mysql

Adapts the `neotales.mysql` client to the shared `neotales.db` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/mysql --name neotales.db.mysql
```

The adapter has no connection pool or transaction service of its own. The underlying client has no TLS transport: `SslMode.Require`, `VerifyCa`, and `VerifyFull` fail closed, while `Prefer` behaves exactly like `Disable` (plaintext).

## What you can do

**Run parameterized queries.** 🐬 `MysqlDb` opens one connection, verifies its session on connect, and serializes statements through a one-slot channel. Hosts must be IP literals. Parameters use `?` placeholders and bind over the prepared-statement protocol.

```blood
let cfg = neotales.db.mysql.config_from_url("mysql://alice:secret@127.0.0.1:3306/shop")?
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    assert neotales.db.Db.dialect() == .Mysql
    let result = neotales.db.query(
        "SELECT email FROM users WHERE id = ?",
        [neotales.db.Value.int(1i64)],
    )?
    assert result.rows[0u64].clone().get_str("email")? == "alice@example.com"
}
```

**Build statements with the dialect-fixed aliases.** 🧱 `select_builder`, `insert_builder`, `update_builder`, and `delete_builder` fix the dialect to `.Mysql`.

```blood
let found = neotales.db.query_compiled(
    neotales.db.mysql.select_builder("users").where_eq("id", neotales.db.Value.int(1i64)).build()?)?
let inserted = neotales.db.mysql.insert_builder("users", ["email"])
    .row([neotales.db.Value.text("bob@example.com")])
    .build()?
neotales.db.execute_compiled(inserted)?
```

**Convert values explicitly.** 🔄 `to_mysql_value` and `from_mysql_value` convert between the shared and client types, with owned `into_*` twins (`into_mysql_value`, `into_mysql_params`, `into_db_result`, `into_db_row`, `into_db_rows`, `into_db_value`) for the hot path. `Bool` reads back as `Int(1)` or `Int(0)`, because MySQL has no native boolean.

```blood
let params = neotales.db.mysql.into_mysql_params([neotales.db.Value.text("widget")])
let err = neotales.db.mysql.from_mysql_error(client_error)
```

**Apply migrations.** 🧭 `migration_runner()` fixes the runner to `.Mysql` (MariaDB connects through the same dialect and client).

```blood
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    neotales.db.mysql.migration_runner().apply_all(migrations)?
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
