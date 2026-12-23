# neotales.clickhouse

A sans-I/O-first ClickHouse HTTP client: configuration and URL
parsing with password redaction, an HTTP/1.1 + `JSONCompact` /
`JSONEachRow` codec, and a client that runs either directly over
`std.sys.Net` or over a provided `ClickhouseTransport` (a scripted
fixture in unit tests, plain TCP against a live server). No
dependencies.

> **Scope:** plaintext HTTP only. `ClickhouseClient.new` fails
> closed on `tls == true` (“TLS requires tls.io”) instead of
> silently downgrading, mirroring `neotales.db.postgres`. Blood is
> pre-alpha — do not use this package with production secrets.

## Install

```blood
Package {
    name: "neotales.clickhouse"
    deps: []
}
```

## Configuration

```blood
let url = neotales.clickhouse.ClickhouseUrl.parse(
    "http://alice:s3cr3t@db.internal:8123/shop")?
let cfg = url.to_config()
cfg.describe()
// http://alice@db.internal:8123/shop (password redacted)
```

`http://`, `https://`, `clickhouse://`, and `clickhouses://` parse
(percent-decoded user/password/database, bracketed IPv6 hosts,
default ports 8123/8443). `database=`, `user=`, `password=`,
`host=`, `port=`, and `secure=` query keys are honoured; anything
else becomes a ClickHouse setting. `describe()` never includes
the password, and parse/validation errors are generic
`InvalidConfig`s that never echo the URL. Build configs by hand
with `ClickhouseConfig.new().with_host(...).with_port(...)
.with_credentials(user, password).with_database(...)
.with_setting(name, value)`.

## Client

```blood
provide { std.sys.Host } {
    let cfg = neotales.clickhouse.ClickhouseConfig.new()
        .with_host(container.host())
        .with_port(host_port.to_u64())
        .with_credentials("blood", "bloodpass")
        .with_database("blooddb")
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?

    assert client.ping()?
    client.execute("CREATE TABLE items (id Int64, name String) ENGINE = MergeTree() ORDER BY id", [])?
    client.execute("INSERT INTO items VALUES (?, ?)",
        [neotales.clickhouse.ClickhouseValue.Int(1i64), neotales.clickhouse.ClickhouseValue.Str("widget")])?

    let found = client.query("SELECT name FROM items WHERE id = ?",
        [neotales.clickhouse.ClickhouseValue.Int(1i64)])?
    assert found.rows[0].clone().get_str("name")? == "widget"

    // Named parameters use {name:Type} placeholders in the SQL.
    let named = client.query_named("SELECT name FROM items WHERE id = {p1:Int64}",
        [("p1", neotales.clickhouse.ClickhouseValue.Int(1i64))])?
    client.insert_json_rows("items", [[
        ("id", neotales.clickhouse.ClickhouseValue.Int(2i64)),
        ("name", neotales.clickhouse.ClickhouseValue.Str("gadget")),
    ]])?
}
```

Positional `?` placeholders are rewritten at bind time to typed
`{p1:Int64}`-style parameters, so integers, floats, booleans, and
strings all bind without `NO_COMMON_TYPE` errors (`NULL` binds as
`Nullable(String)`; see `rewrite_positional_params`). `execute`
sends no forced output format (with `mutations_sync=1` and
`lightweight_deletes_sync=2`), so DDL/INSERT/DELETE run cleanly;
`query` forces `default_format=JSONCompact` and decodes rows into
typed `ClickhouseRow`s (`get_i64`, `get_u64`, `get_f64`, `get_bool`,
`get_str`, `get_bytes`, `is_null`). Server exceptions surface as
`ClickhouseError.Server` with the `X-ClickHouse-Exception-Code`.

The same methods ride a transport as `ping_via` / `query_via` /
`execute_via` / `query_named_via` / `execute_named_via` /
`insert_json_rows_via` — provide
`ClickhouseTransport.Fixture([...])` (scripted `ClickhouseResponse`s,
requests inspectable via `ClickhouseTransport.recorded()`) in tests,
or `ClickhouseTransport.Tcp("127.0.0.1:8123")` against a live server.

## Connection pool

A bounded, single-owner pool of `ClickhouseClient`s. Clients are
stateless (config only — each request opens its own short-lived
connection), so the pool simply bounds how many clients are
checked out at once and reuses idle ones:

```blood
provide { std.sys.Host } {
    let pool = neotales.clickhouse.ClickhousePool.new(
        neotales.clickhouse.ClickhousePoolConfig.new(cfg).with_max_size(2u64))?
    let client = pool.acquire()?
    assert client.ping()?
    client.execute("INSERT INTO items VALUES (?, ?)",
        [neotales.clickhouse.ClickhouseValue.Int(1i64), neotales.clickhouse.ClickhouseValue.Str("widget")])?
    pool.release(move client)
    // A later acquire() reuses the idle client after a ping()
    // validation probe (validate_on_acquire, default on).
    pool.close_all()
}
```

Defaults: `max_size` 4, `validate_on_acquire` true. At capacity,
`acquire` fails with `Connection("pool exhausted")` instead of
blocking; unhealthy idle clients are transparently discarded and
replaced. The pool is a single-owner value (not shared across
tasks).

## Wire codec (sans-I/O)

- `ClickhouseRequest` / `ClickhouseResponse`: HTTP/1.1 with
  `Host`, `X-ClickHouse-User`/`-Key`/`-Database`,
  `Content-Length`, `Connection: close`, chunked decoding, and
  case-insensitive header lookup. `redacted_headers()` replaces
  the key with `<redacted>`; `describe()` never carries it.
- `rewrite_positional_params(sql, params)`: skips `'...'` (with
  `''`/`\'` escapes), `"..."`, `` `...` ``, `--` line comments,
  and `/*...*/` blocks; fails `Query` on a count mismatch.
- `decode_json_compact(body)` / `decode_json(body)`: ClickHouse
  encodes `Int64`/`UInt64` as JSON strings — those parse back to
  `Int`/`UInt` by column type (unwrapping `Nullable(...)` and
  `LowCardinality(...)`), `null` to `Null`, `Bool` from JSON
  booleans and `0`/`1`, everything else to `Str`.
- `encode_json_each_row(rows)`: newline-delimited JSON objects
  for `INSERT ... FORMAT JSONEachRow`.

## Tests

```sh
blood test lib/clickhouse
```

Unit tests pin config/URL redaction, the HTTP codec (including
chunked bodies and exception codes), `?` rewriting, `JSONCompact`
decoding of stringified ints/`Nullable`/`LowCardinality`/`Bool`/
floats/`NULL`, and fixture-transport client round-trips. A live
test (gated on `neotales.test_containers_lite.is_available()`)
starts `clickhouse/clickhouse-server:24.8-alpine` via
`clickhouse_request("blood", "bloodpass", "blooddb")` and exercises
ping, DDL, parameterized insert/select (positional and named),
`insert_json_rows`, delete, drop, and server-error reporting. The
package declares `test_deps: [Dep { name: "neotales.test_containers_lite" }]`
for exactly this.
