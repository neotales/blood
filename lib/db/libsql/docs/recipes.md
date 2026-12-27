# neotales.db.libsql recipes

Back to the [README](../README.md). See also the [reference](reference.md). The standalone client is `neotales.libsql`.

## Provide the service

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    assert neotales.db.Db.dialect() == .Libsql
    assert !cfg.describe().contains("my-token")
    let written = neotales.db.Db.query(
        "INSERT INTO items (id, name) VALUES (?, ?) RETURNING name",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")],
    )?
    assert written.rows[0u64].clone().get_str("name")? == "widget"
}
```

`LibsqlDb` needs only `std.sys.Net` for its operations. Client construction never dials. A plaintext endpoint with an auth token is accepted only for loopback hosts; a token over a remote plaintext endpoint fails config validation, as do tokens containing whitespace or header control characters.

## Build statements with the aliases

```blood
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    let found = neotales.db.query_compiled(
        neotales.db.libsql.select_from("items")
            .columns(["name"])
            .where_eq("id", neotales.db.Value.int(1i64))
            .build()?)?
    let updated = neotales.db.libsql.update_table("items")
        .set("name", neotales.db.Value.text("gadget"))
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(updated)?
    let deleted = neotales.db.libsql.delete_from("items")
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(deleted)?
}
```

## Run statements through a client directly

```blood
let client = neotales.db.libsql.client_for(cfg)?
let found = neotales.db.libsql.query_with(client, "SELECT name FROM items WHERE id = ?", [
    neotales.db.Value.int(1i64),
])?
let changed = neotales.db.libsql.execute_with(client, "INSERT INTO items (id, name) VALUES (?, ?)", [
    neotales.db.Value.int(2i64),
    neotales.db.Value.text("gadget"),
])?
let batched = neotales.db.libsql.execute_batch(client, [
    neotales.db.insert_into(.Libsql, "items", ["id"])
        .row([neotales.db.Value.int(3i64)])
        .build()?,
])?
```

`execute_batch` sends the statements as one transactional Hrana batch, so a failing step rolls the batch back server-side. Single statements go through `check_statement_sql` first: empty, comment-only, NUL-bearing, or multi-statement SQL is rejected with `DbError` before anything is sent.

## Use a client transaction

The `Db` layer is autocommit per statement and there is no `TxDb` layer here. For interactive transactions, drop to the client handle.

```blood
let client = neotales.db.libsql.client_for(cfg)?
var tx = neotales.db.libsql.begin_transaction(client)?
tx.execute("INSERT INTO items (id) VALUES (?)", [neotales.libsql.HranaValue.int(2i64)])?
let seen = tx.query("SELECT name FROM items WHERE id = ?", [neotales.libsql.HranaValue.int(2i64)])?
tx.commit()?
```

`commit()` and `rollback()` close the transaction (and its baton). Using a closed transaction fails with a connection error. Note the parameter types here are `neotales.libsql.HranaValue`, not `neotales.db.Value`: convert with `to_hrana_value` at the boundary.

## Convert values and results explicitly

```blood
let params = neotales.db.libsql.to_hrana_params([
    neotales.db.Value.int(1i64),
    neotales.db.Value.bool(true),
    neotales.db.Value.Null,
])
let statement = neotales.db.libsql.to_hrana_statement(compiled)
let statements = neotales.db.libsql.to_hrana_statements([compiled])
let result = neotales.db.libsql.from_hrana_result(hrana_result)?
let row = neotales.db.libsql.from_hrana_row(hrana_row)?
let value = neotales.db.libsql.from_hrana_value(hrana_value)
let err = neotales.db.libsql.to_db_error(libsql_error)
```

Row conversion validates the parallel column and value slices with `Row.try_new`, so a length mismatch or duplicate column name fails with `DbError.TypeMismatch` instead of producing an ambiguous row. `last_insert_rowid` on the Hrana side has no `Db` counterpart and is dropped in `from_hrana_result`.

## Apply migrations

```blood
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    let runner = neotales.db.libsql.migration_runner()
    runner.ensure_table()?
    runner.apply_all(migrations)?
}
```

`neotales.db.libsql.migration_table_sql()` returns the libSQL ledger DDL. As with every provider, the migration SQL itself must be valid SQLite-family SQL for the server you connect to.

## Handle errors

Construction failures for TLS endpoints map to `DbError.Connection` (the underlying message mentions `tls.io`) and never fall back to plaintext. Server errors map by class onto `DbError` through `to_db_error`.

```blood
let tag = try {
    neotales.db.libsql.client_for(neotales.libsql.LibsqlConfig.from_url("libsql://db.example.com")?)?
    "ran"
} catch {
    neotales.db.DbError.Connection { .. } => "tls",
    _ => ?,
}
assert tag == "tls"
```
