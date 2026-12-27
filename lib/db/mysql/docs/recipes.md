# neotales.db.mysql recipes

Back to the [README](../README.md). See also the [reference](reference.md). The standalone client is `neotales.mysql`.

## Provide the service

```blood
let cfg = neotales.db.mysql.config_from_url("mysql://alice:secret@127.0.0.1:3306/shop")?
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    assert neotales.db.Db.dialect() == .Mysql
    assert neotales.db.mysql.dialect() == .Mysql
    neotales.db.Db.execute("CREATE TABLE IF NOT EXISTS users (id INT PRIMARY KEY, email TEXT)", [])?
    let written = neotales.db.Db.execute(
        "INSERT INTO users (id, email) VALUES (?, ?)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("alice@example.com")],
    )?
    assert written.rows_affected == 1u64
    let rows = neotales.db.Db.query("SELECT email FROM users WHERE id = ?", [
        neotales.db.Value.int(1i64),
    ])?
    assert rows.rows[0u64].clone().get_str("email")? == "alice@example.com"
}
```

On connect the layer forces `SET SESSION autocommit = 1` and then verifies the session: autocommit on, `utf8mb4` for the client, connection, and results charsets, and no `NO_BACKSLASH_ESCAPES` or `ANSI_QUOTES` in `sql_mode` (`SessionValues` and `session_hygiene_ok` in the adapter). A server whose session fails those checks makes the layer fail to open with `UnsupportedDialect`.

## Know the connection discipline

The layer checks its single connection out of a one-slot channel per statement. A statement that fails with a server `ERR` packet (a syntax error, a constraint violation) leaves the wire synchronized, so the connection is returned and the layer stays usable. A statement that poisons the connection (a broken stream, a closed socket, or a still-open transaction from a raw `BEGIN`) discards it: the socket is closed, rolling back any open transaction server-side, and every later statement fails fast with `DbError.Connection` until you exit the `provide` block and open a fresh layer. There is no transparent reconnect.

## Build statements with the aliases

```blood
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    let found = neotales.db.query_compiled(
        neotales.db.mysql.select_builder("users")
            .columns(["email"])
            .where_eq("id", neotales.db.Value.int(1i64))
            .build()?)?
    let updated = neotales.db.mysql.update_builder("users")
        .set("email", neotales.db.Value.text("alice2@example.com"))
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(updated)?
    let deleted = neotales.db.mysql.delete_builder("users")
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(deleted)?
}
```

`execute` discards produced rows per the `Db.execute` contract and returns only `rows_affected`; use `query` to keep rows.

## Convert values and errors explicitly

```blood
let sent = neotales.db.mysql.to_mysql_value(neotales.db.Value.bool(true))
let back = neotales.db.mysql.from_mysql_value(sent)
let params = neotales.db.mysql.into_mysql_params([neotales.db.Value.int(1i64)])
let result = neotales.db.mysql.into_db_result(client_result)
let rows = neotales.db.mysql.into_db_rows(client_rows)
let err = neotales.db.mysql.from_mysql_error(client_error)
```

Borrowing forms (`to_mysql_value`, `from_mysql_value`, `from_mysql_result`, `from_mysql_row`, `from_mysql_rows`) copy payloads once; the `into_*` twins move them. Unsigned column values above the `i64` range and column types the client does not decode fail conversion with `DbError` rather than wrapping. `is_auth_server_error(code, sql_state)` classifies authentication failures.

## Apply migrations

```blood
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    let runner = neotales.db.mysql.migration_runner()
    runner.ensure_table()?
    runner.apply_all(migrations)?
    runner.rollback(migrations, 1u64)?
}
```

`neotales.db.mysql.migration_table_sql()` returns the MySQL ledger DDL.

## Transactions: use the client directly

There is no `TxDb` layer and no transaction service in this adapter, and a raw `BEGIN` through `Db.execute` will discard the layer connection when the transaction is left open. For explicit transactions, hold a `neotales.mysql.MysqlConnection` (or a pooled connection) yourself; see the `neotales.mysql` recipes.
