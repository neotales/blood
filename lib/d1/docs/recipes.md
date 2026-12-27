# neotales.d1 recipes

Back to the [README](../README.md). See also the [reference](reference.md). For the shared `neotales.db` service, see `neotales.db.d1`.

## Configure the client

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
    .with_timeout_ms(10000u64)
cfg.validate()?
let shown = cfg.describe()
```

Defaults: endpoint `https://api.cloudflare.com/client/v4` and a default timeout. The default endpoint is HTTPS, which the built-in TCP path cannot serve (see the reference), so local development points the endpoint at an emulator or proxy over `http://`. `D1Endpoint.parse(endpoint)` exposes the parsed host, port, and path parts (`address()`, `host_header()`, `is_https()`), and the config derives `host()`, `port()`, `query_path()`, `raw_path()`, and `is_https()` from it.

## Query and execute over TCP

```blood
provide { std.sys.Host } {
    var client = neotales.d1.D1Client.new(cfg)?

    client.execute_tcp(
        "CREATE TABLE IF NOT EXISTS users (id INTEGER PRIMARY KEY, name TEXT, email TEXT UNIQUE)",
        [],
    )?
    let changed = client.execute_tcp(
        "INSERT INTO users (id, name, email) VALUES (?, ?, ?)",
        [
            neotales.d1.D1Value.int(7i64),
            neotales.d1.D1Value.text("ada"),
            neotales.d1.D1Value.text("a@x.io"),
        ],
    )?
    assert changed == 1u64

    let rows = client.query_tcp("SELECT name FROM users WHERE email = ?", [
        neotales.d1.D1Value.text("a@x.io"),
    ])?
    assert rows[0u64].clone().get_str("name")? == "ada"

    let returning = client.query_tcp(
        "INSERT INTO users (name, email) VALUES (?, ?) RETURNING id, email",
        [neotales.d1.D1Value.text("grace"), neotales.d1.D1Value.text("g@x.io")],
    )?
}
```

`execute_tcp` returns the affected row count and discards returned rows; use `query_tcp` for writes with `RETURNING`. `execute_with_meta_tcp` and `query_raw_tcp` return the `meta` block (rows read and written, last row id, bookmark) and the raw columnar result respectively.

## Batch statements

```blood
provide { std.sys.Host } {
    var client = neotales.d1.D1Client.new(cfg)?
    let results = client.batch_tcp([
        neotales.d1.D1Statement.new("INSERT INTO users (id, name) VALUES (?, ?)", [
            neotales.d1.D1Value.int(1i64),
            neotales.d1.D1Value.text("ada"),
        ]),
        neotales.d1.D1Statement.sql_only("INSERT INTO users (id, name) VALUES (2, 'grace')"),
    ])?
    assert results.len() == 2u64
}
```

## Run through a provided transport

```blood
provide { neotales.d1.D1Transport.TcpForConfig("127.0.0.1:8787", cfg.clone()) } {
    var client = neotales.d1.D1Client.new(cfg)?
    let rows = client.query("SELECT name FROM users WHERE id = ?", [
        neotales.d1.D1Value.int(7i64),
    ])?
}
```

`D1Transport.Tcp(address)` is the bare TCP layer (IP literal, no DNS, token sent in plaintext). `TcpForConfig` applies the config timeout and fails closed on HTTPS configs. In tests, `D1Transport.Fixture([D1HttpResponse.json(200u64, body)])` scripts responses and records requests; an exhausted script fails with `Connection`.

## Work with sessions and bookmarks

```blood
var client = neotales.d1.D1Client.new(cfg)?
    .with_session(neotales.d1.D1Session.first_primary())
let rows = client.query_tcp("SELECT name FROM users", [])?
let next = client.bookmark()?
var resumed = neotales.d1.D1Client.new(cfg)?
    .with_session(neotales.d1.D1Session.from_bookmark(next))
let cleared = resumed.clear_session()
```

`D1Session` constructors: `empty`, `first_primary`, `first_unconstrained`, `new(bookmark)`, and `from_bookmark(bookmark)`, with `advance(bookmark)` and `advance_str(next)` to move a session forward. `D1Bookmark` variants are `FirstPrimary`, `FirstUnconstrained`, and `Opaque(str)`; `try_from_str` and `try_opaque` validate bookmark strings (header-safe characters only) and `validate` rejects anything else. Pool release can reset the session (`D1PoolConfig.with_reset_session_on_release`).

## Read typed values

```blood
assert row.clone().get_i64("id")? == 7i64
assert row.clone().get_str("name")? == "ada"
assert row.clone().get_f64("score")? == 1.5f64
assert row.clone().get_blob("data")? == [1u8, 2u8]
assert row.clone().is_null("note")?
let value = row.clone().get("name")?
```

`D1RawResult.to_rows(result)` converts a raw columnar result into `D1Row`s. `D1QueryResult.new(rows, meta, success)` and `D1RawResult.new(columns, rows, meta, success)` build results by hand for decoders and tests.

## Pool clients

```blood
let pool = neotales.d1.D1Pool.new(
    neotales.d1.D1PoolConfig.new(cfg).with_max_size(2u64))?
var client = pool.acquire()?
pool.release(move client)
pool.close_all()
```

The pool hands out clients built from one config and rejects checkout past `max_size`. Releasing a client whose session does not match the pool config resets it when `with_reset_session_on_release(true)` is set.

## Handle errors

Failures are `D1Error` values: `Connection` for transport failures and the fail-closed HTTPS endpoints, `Query` for server-side SQL failures, `Protocol` for malformed or unsupported response framing, and `InvalidConfig` for config and encoding problems. API errors decode into `D1ApiError` (code and message), and `describe(err)` never includes the token.

```blood
let tag = try {
    client.query_tcp("SELEC oops", [])?
    "ran"
} catch {
    neotales.d1.D1Error.Query { .. } => "query",
    _ => ?,
}
```
