# neotales.db.postgres recipes

Back to the [README](../README.md). See also the [reference](reference.md).

## Build a config

`PgConfig.new()` defaults to `localhost:5432`, `sslmode=prefer`, no credentials, 10s connect timeout, and 30s I/O timeout. `PgConfig.for_database(user, host, port, database)` starts from those defaults. Hosts must be IP literals: `std.sys.Net` connects by address, so a hostname fails at dial time. Plaintext (`Disable`, or `Prefer` falling back) requires a loopback host (`127.0.0.0/8`, `::1`, or `localhost`) unless you set `.with_allow_insecure_plaintext(true)`. Cleartext and MD5 authentication likewise require loopback or `.with_allow_weak_auth(true)`.

```blood
let cfg = neotales.db.postgres.PgConfig
    .for_database("app", "127.0.0.1", 5432u64, "app")
    .with_password("secret")
    .with_ssl_mode(neotales.db.postgres.SslMode.Disable)
    .with_application_name("my-app")
    .with_connect_timeout_ms(5000u64)
    .with_io_timeout_ms(10000u64)
    .with_statement_timeout_ms(2000u64)
cfg.validate()?
```

For a URL, use `PgUrl.parse(... )?.config()` rather than a config constructor: the URL parser honours `sslmode`, `application_name`, and the libpq-style timeout keys, rejects duplicates, and never imports the plaintext or weak-auth opt-ins from the URL.

```blood
let cfg = neotales.db.postgres.PgUrl.parse(
    "postgres://app:secret@127.0.0.1:5432/app?sslmode=disable&application_name=my-app",
)?.config()
let shown = cfg.describe()
// postgres://app@127.0.0.1:5432/app?sslmode=disable (password redacted)
```

## Connect directly

`PgConnection` is linear: `connect` creates it, every operation borrows it mutably, and `close(move conn)` consumes it exactly once. A failed statement is drained to `ReadyForQuery` before the error surfaces, so the connection stays usable after a plain SQL mistake. Transport or framing failures poison it (`is_poisoned`), and pools discard poisoned connections.

```blood
provide { std.sys.Host } {
    var conn = neotales.db.postgres.PgConnection.connect(cfg)?
    defer neotales.db.postgres.PgConnection.close(move conn)

    let changed = conn.execute_params(
        "INSERT INTO items (id, name) VALUES ($1, $2)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")],
    )?
    let rows = conn.query_params(
        "SELECT name FROM items WHERE id = $1",
        [neotales.db.Value.int(1i64)],
    )?
    assert rows[0u64].clone().get_str("name")? == "widget"

    conn.begin()?
    conn.execute_params(
        "INSERT INTO items (id, name) VALUES ($1, $2)",
        [neotales.db.Value.int(2i64), neotales.db.Value.text("ghost")],
    )?
    conn.rollback()?
    assert conn.transaction_status() == 73u8
}
```

`execute` and `query` take raw SQL without parameters; `execute_params` and `query_params` take `Vec<neotales.db.Value>` in placeholder order. Placeholders are `$1`, `$2`, and so on. `backend_pid()` returns the server backend pid, `is_ready()` and `is_closed()` report state, and `cancel()` sends a cancel request for the running query.

## Provide the `Db` service

```blood
provide { std.sys.Host, neotales.db.postgres.PgDb(cfg) } {
    assert neotales.db.Db.dialect() == .Postgres
    neotales.db.Db.execute("CREATE TABLE IF NOT EXISTS items (id INT PRIMARY KEY, name TEXT)", [])?
    let written = neotales.db.Db.query(
        "INSERT INTO items (id, name) VALUES ($1, $2) RETURNING name",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")],
    )?
    assert written.rows[0u64].clone().get_str("name")? == "widget"
}
```

Provide either `PgDb` or `PgTxDb` for a given block, not both: `PgTxDb` is the transactional superset on the same connection shape.

## Run a transaction through `PgTxDb`

```blood
provide { std.sys.Host, neotales.db.postgres.PgTxDb(cfg) } {
    let tx = neotales.db.TxDb.begin(.Serializable)?
    let written = neotales.db.TxDb.execute(
        "INSERT INTO items (id, name) VALUES ($1, $2)",
        [neotales.db.Value.int(10i64), neotales.db.Value.text("widget")],
    )?
    assert written.rows_affected == 1u64
    neotales.db.TxDb.commit(move tx)?
}
```

If a statement inside the transaction fails, the transaction is aborted server-side. `commit` then fails with a query error (`postgres COMMIT rolled back an aborted transaction`) instead of silently succeeding, and the ghost write is gone. Capture fallible results before the consuming `commit` or `rollback` so the linear handle is consumed on every path.

## Pool connections

```blood
provide { std.sys.Host } {
    let pool = neotales.db.postgres.PgPool.new(
        neotales.db.postgres.PgPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.db.postgres.PgPool.close_all(move pool)

    var conn = pool.acquire()?
    assert pool.in_use_count() == 1u64
    let probed = conn.query("SELECT 1 AS one")?
    assert probed[0u64].clone().get_i64("one")? == 1i64
    pool.release(move conn)
    assert pool.idle_count() == 1u64
}
```

Checkout past `max_size` fails with `Connection("pool exhausted")`. A released connection that is closed, poisoned, or still in a transaction is discarded rather than pooled; a reusable one is rolled back to idle and sent `DISCARD ALL` to clear session state. `PgPoolConfig.with_validate_on_acquire(bool)` controls the `SELECT 1` probe on reused connections. `pool.discard(move conn)` closes a connection without returning it.

## Handle errors

Server errors surface as `neotales.db.DbError` values whose messages carry the PostgreSQL SQLSTATE, for example `query:postgres error 42P01: relation "..." does not exist` for an undefined table. Match on the variant, not the message text.

```blood
let tag = try {
    conn.query("SELECT * FROM missing_table")?
    "ran"
} catch {
    neotales.db.DbError.Query { .. } => "query",
    _ => ?,
}
assert tag == "query"
```

`PgClient` and the `encode_*` wire helpers (startup, parse, bind, describe, execute, flush, sync, terminate, cancel, password) are public for protocol tests and custom transports. `PgClient.new(config)`, `feed(bytes)`, and `next_message()` drive the codec without a socket.
