# neotales.libsql recipes

Back to the [README](../README.md). See also the [reference](reference.md). For the shared `neotales.db` service, see `neotales.db.libsql`.

## Build a config

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080/base")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
let described = cfg.describe()
let path = cfg.pipeline_path()
let host_header = cfg.host_header()
```

URL forms: `http://host[:port]` (plaintext, default port 80), `libsql://host[:port]` and `https://host[:port]` (TLS, default 443, fails closed at client construction), `ws://` (mapped to plaintext), and `wss://` (TLS, fails closed). `LibsqlUrl.parse(...)?.config()` gives the same result with the parsed URL struct in hand. `LibsqlConfig.new(host, port)` starts plaintext with no token. Validation rejects empty hosts, port 0, zero timeouts, non-absolute or space/backslash-bearing base paths, and auth tokens with whitespace or control characters. A `describe()` rendering shows `auth=<redacted>` when a token is set and never the token itself.

## Execute and query

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?

    client.execute("CREATE TABLE IF NOT EXISTS items (id INTEGER PRIMARY KEY, name TEXT)")?
    let inserted = client.execute("INSERT INTO items (id, name) VALUES (?, ?)", [
        neotales.libsql.HranaValue.int(1i64),
        neotales.libsql.HranaValue.text("widget"),
    ])?
    let found = client.query("SELECT name FROM items WHERE id = ?", [
        neotales.libsql.HranaValue.int(1i64),
    ])?
    assert found.rows[0u64].clone().get_str("name")? == "widget"
    let returning = client.query(
        "INSERT INTO items (name) VALUES (?) RETURNING id, name",
        [neotales.libsql.HranaValue.text("gadget")],
    )?
}
```

`execute` sends the statement with `want_rows: false`; `query` sends it with `want_rows: true`, so a write with `RETURNING` returns rows through `query`. Results are `HranaResult` values with `rows`, `affected_row_count`, and `last_insert_rowid` fields.

## Run a transactional batch

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?
    let results = client.batch([
        neotales.libsql.HranaStatement.new("INSERT INTO items (id, name) VALUES (?, ?)", [
            neotales.libsql.HranaValue.int(1i64),
            neotales.libsql.HranaValue.text("widget"),
        ]),
        neotales.libsql.HranaStatement.new("UPDATE items SET name = ? WHERE id = ?", [
            neotales.libsql.HranaValue.text("gadget"),
            neotales.libsql.HranaValue.int(1i64),
        ]),
    ])?
    assert results.len() == 2u64
}
```

`batch` wraps the steps in server-side `BEGIN`, `COMMIT`, and `ROLLBACK` bookkeeping, each step conditioned on the previous one succeeding, and returns one `HranaResult` per caller statement. `BatchResult.first_error(result)` surfaces the first step error when the server reports one.

## Run a transaction

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?
    var tx = client.begin()?
    assert !tx.is_closed()
    tx.execute("INSERT INTO items (id) VALUES (?)", [neotales.libsql.HranaValue.int(2i64)])?
    let seen = tx.query("SELECT name FROM items WHERE id = ?", [neotales.libsql.HranaValue.int(2i64)])?
    tx.rollback()?
    assert tx.is_closed()
}
```

`begin()` runs a `BEGIN` on a fresh baton stream and fails if the server does not confirm a transaction (there is no silent autocommit fallback). The transaction keeps its baton in `tx.baton()` (redacted by the `Show` rendering) and any advertised `base_url` in `tx.base_url()`; a baton redirect to a different origin, a `ws` endpoint, or a TLS endpoint fails closed rather than forwarding the token. `commit()` and `rollback()` send the finishing statement plus `close` and mark the transaction closed even when finishing fails.

## Run a script with `sequence`

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?
    client.sequence("CREATE TABLE IF NOT EXISTS items (id INTEGER PRIMARY KEY, name TEXT); INSERT INTO items (name) VALUES ('widget');")?
}
```

## Pool clients

```blood
provide { std.sys.Host } {
    let pool = neotales.libsql.LibsqlPool.new(
        neotales.libsql.LibsqlPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.libsql.LibsqlPool.close_all(move pool)

    var client = pool.acquire()?
    assert pool.in_use_count() == 1u64
    client.execute("INSERT INTO items (name) VALUES (?)", [neotales.libsql.HranaValue.text("widget")])?
    pool.release(move client)
    assert pool.idle_count() == 1u64
}
```

`LibsqlPoolConfig.with_validate_on_acquire(bool)` controls the `SELECT 1` probe on reused clients. Checkout past `max_size` fails instead of opening past the cap.

## Read typed values

```blood
assert result.rows[0u64].clone().get_str("name")? == "widget"
assert result.rows[0u64].clone().get_i64("id")? == 1i64
assert result.rows[0u64].clone().is_null("note")?
assert result.rows[0u64].clone().get_blob("data")? == [1u8, 2u8]
```

`HranaRow.new(columns, values)` builds rows by hand for decoders and tests. Boolean parameters have no distinct wire type: `HranaValue.bool(true)` encodes as the integer 1 and reads back as `Int`.

## Handle errors

Failures are `LibsqlError` values: `InvalidConfig` for bad configs and URLs, `Connection` for transport failures and every TLS endpoint, `Protocol` for malformed responses, and `Query` for server-reported statement errors (with `HranaError.is_constraint(e)` classifying constraint failures). `describe(err)` renders one secret-free line.

```blood
let tag = try {
    neotales.libsql.LibsqlClient.new(neotales.libsql.LibsqlConfig.from_url("libsql://db.example.com")?)?
    "ran"
} catch {
    neotales.libsql.LibsqlError.Connection { .. } => "tls",
    _ => ?,
}
assert tag == "tls"
```

The wire codec is public for tests and custom transports: `PipelineRequest.new(requests)` and `PipelineRequest.with_baton(baton, requests)` build requests, `Stmt.new(sql)` and `Stmt.with_args(sql, args, want_rows)` build statements, `Batch.transactional(stmts)` builds a batch, and `parse_pipeline_response` and `parse_pipeline_response_bytes` decode responses. `PipelineResponse.first_execute()`, `first_batch()`, and `check_ok()` extract results.
