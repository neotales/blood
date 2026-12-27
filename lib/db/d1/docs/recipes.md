# neotales.db.d1 recipes

Back to the [README](../README.md). See also the [reference](reference.md). The standalone client is `neotales.d1`.

## Provide the layer over the built-in TCP transport

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    assert neotales.db.Db.dialect() == .D1
    neotales.db.Db.execute(
        "CREATE TABLE IF NOT EXISTS users (id INTEGER PRIMARY KEY, name TEXT)",
        [],
    )?
    let written = neotales.db.Db.query(
        "INSERT INTO users (id, name) VALUES (?, ?) RETURNING id, name",
        [neotales.db.Value.int(7i64), neotales.db.Value.text("ada")],
    )?
    assert written.rows[0u64].clone().get_str("name")? == "ada"
}
```

The built-in TCP path dials IP literals and sends the bearer token in plaintext HTTP. An `https://` endpoint fails closed with `DbError.Connection`. Point the emulator or a local TLS-terminating proxy at `http://`, or use the transport layer.

## Provide the layer over a transport

The config, endpoint, and session handling stay the same; only the wire changes.

```blood
provide { std.sys.Host, neotales.d1.D1Transport.TcpForConfig("127.0.0.1:8787", cfg.clone()), neotales.db.d1.Db.D1WithTransport(cfg.clone()) } {
    let rows = neotales.db.Db.query("SELECT name FROM users WHERE id = ?", [
        neotales.db.Value.int(7i64),
    ])?
}
```

In tests, `D1Transport.Fixture([D1HttpResponse.json(200u64, body)])` scripts the responses and records every request, with no socket at all.

## Run a client directly with the adapter helpers

```blood
var client = neotales.db.d1.client_for(cfg)?
let found = neotales.db.d1.query_with_tcp(mut client, "SELECT name FROM users WHERE id = ?", [
    neotales.db.Value.int(7i64),
])?
let changed = neotales.db.d1.execute_with_tcp(mut client, "UPDATE users SET name = ? WHERE id = ?", [
    neotales.db.Value.text("grace"),
    neotales.db.Value.int(7i64),
])?
```

`client_for(config)` builds a client, validating the config and mapping construction failures onto `DbError`; it accepts HTTPS endpoints for use with a secure transport. `plain_client_for(config)` additionally refuses HTTPS endpoints at construction, for plain-TCP use. Transport variants (`query_with`, `execute_with`, `execute_batch`) need a provided `D1Transport`; the `*_tcp` twins need `std.sys.Net`.

## Execute a batch

```blood
var client = neotales.db.d1.client_for(cfg)?
let results = neotales.db.d1.execute_batch_tcp(mut client, [
    neotales.db.insert_into(.D1, "users", ["id", "name"])
        .row([neotales.db.Value.int(1i64), neotales.db.Value.text("ada")])
        .build()?,
    neotales.db.insert_into(.D1, "users", ["id", "name"])
        .row([neotales.db.Value.int(2i64), neotales.db.Value.text("grace")])
        .build()?,
])?
```

A batch sends the statements to the D1 batch endpoint in one request. The adapter splits any compiled statement that still contains several SQL statements (`split_statements`, `split_d1_statement`) before binding, since D1 binds one statement per part.

## Build statements with the dialect-fixed builders

```blood
let found = neotales.db.query_compiled(
    neotales.db.d1.select_builder("users").where_eq("id", neotales.db.Value.int(7i64)).build()?)?
let inserted = neotales.db.d1.insert_builder("users", ["id", "name"])
    .row([neotales.db.Value.int(8i64), neotales.db.Value.text("lin")])
    .build()?
```

Aliases: `select_builder`, `insert_builder`, `update_builder`, and `delete_builder`, all fixed to `.D1`.

## Convert values explicitly

Every conversion has a borrowing form and an owned `into_*` twin. The borrowing forms copy text and blob payloads once; the layer hot paths use the owned twins.

```blood
let sent = neotales.db.d1.db_value_to_d1(neotales.db.Value.text("ada"))
let back = neotales.db.d1.d1_value_to_db(sent)
let owned = neotales.db.d1.into_d1_value(neotales.db.Value.int(7i64))
let statement = neotales.db.d1.statement_from_compiled(compiled)
let err = neotales.db.d1.d1_error_to_db(client_error)
```

`validate_params(params)` and `validate_value(value)` reject values D1 cannot bind (notably non-finite floats) before a request is built. `placeholder_count(sql)` counts `?` placeholders outside string literals.

## Apply migrations

```blood
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    let runner = neotales.db.d1.migration_runner()
    runner.ensure_table()?
    runner.apply_all(migrations)?
    runner.rollback(migrations, 1u64)?
}
```

`neotales.db.d1.migration_table_sql()` returns the D1 ledger DDL. Error messages from this adapter scrub the API token (`scrub_token(message, token)`, and `d1_error_to_db_with_token` for errors that may embed it), so a token never appears in a log line through this path.

## Handle errors

```blood
let tag = try {
    neotales.db.Db.query("SELEC oops", [])?
    "ran"
} catch {
    neotales.db.DbError.Query { .. } => "query",
    neotales.db.DbError.Connection { .. } => "connection",
    _ => ?,
}
```
