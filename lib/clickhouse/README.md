# neotales.clickhouse

A ClickHouse HTTP client: configuration and URL parsing with
password redaction, a sans-I/O HTTP/1.1 + `JSONCompact` /
`JSONEachRow` codec, and a client that runs either directly over
`std.sys.Net` or over a provided `ClickhouseTransport` (a scripted
fixture in unit tests, plain TCP against a live server). The
connection pool is the exception to the sans-I/O shape: it
hardcodes the direct-`std.sys.Net` path (see "Connection pool").
No dependencies.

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
(percent-decoded user/password/database and query keys, strict
UTF-8 decoding, bracketed IPv6 hosts — `[::1]` is stored as
`::1` and re-bracketed wherever an authority is formatted;
unbracketed IPv6 and trailing junk after `]` are rejected),
default ports 8123/8443. `database=` (and its `db=` alias),
`user=`, `password=`, `port=`, and `secure=` query keys are
honoured; a `host=` override and any `#fragment` are rejected.
`secure=` accepts only `1`/`true`/`0`/`false`, and `0`/`false`
on an `https://`/`clickhouses://` URL fails instead of
downgrading to plaintext; anything else in the query becomes a
ClickHouse setting. `ClickhouseUrl.parse` runs the result
through `ClickhouseConfig.validate()` (reserved settings such
as `query`, `default_format`, and `param_*` are rejected
there). `describe()` never includes the password, and
parse/validation errors are generic `InvalidConfig`s that never
echo the URL. Build configs by hand with
`ClickhouseConfig.new().with_host(...).with_port(...)
.with_credentials(user, password).with_database(...)
.with_setting(name, value)`.

Dialing: the direct client methods (`ping`, `query`, ...)
accept IP-literal hosts and `localhost` (any case) only — they
need just `std.sys.Net`, which keeps wrappers such as
`neotales.db.clickhouse` source-compatible. Hostnames resolve
on the `ClickhouseTransport.Tcp` path via `std.sys.Dns`, so the
`db.internal` example above works through `ping_via` /
`query_via` etc. under `Tcp`, but not through the direct
methods. `timeout_ms` is an overall budget enforced on
connect, send, and read (`0` is rejected by `validate()`).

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
sends no forced output format (with `mutations_sync=1`,
`lightweight_deletes_sync=2`, and `async_insert=0` forced on
writes, so a server profile defaulting to async inserts cannot
acknowledge before persistence), so DDL/INSERT/DELETE run
cleanly; `query`/`query_named` additionally send
`mutations_sync=1` and `lightweight_deletes_sync=2` alongside
`default_format=JSONCompact`, and decode rows into typed
`ClickhouseRow`s (`get_i64`, `get_u64`, `get_f64`, `get_bool`,
`get_str`, `get_bytes`, `is_null`). `get_i64` fails with
`TypeMismatch` for a `UInt64` above `i64::MAX` rather than
wrapping. `get_bytes` returns a `Str` column's UTF-8 bytes;
non-UTF-8 `String` bytes cannot round-trip through the JSON
text codecs (a non-UTF-8 response body fails with `Protocol`
instead of being lossily decoded). Server exceptions surface
as `ClickhouseError.Server` with the
`X-ClickHouse-Exception-Code` (`0` when the header is absent —
the HTTP status is never substituted into the code).

The same methods ride a transport as `ping_via` / `query_via` /
`execute_via` / `query_named_via` / `execute_named_via` /
`insert_json_rows_via` — provide
`ClickhouseTransport.Fixture([...])` (scripted `ClickhouseResponse`s,
requests inspectable via `ClickhouseTransport.recorded()`) in tests,
or `ClickhouseTransport.Tcp("127.0.0.1:8123")` against a live server
(hostnames resolve via `std.sys.Dns`; a 30s overall timeout bounds
connect/send/read unless you use
`ClickhouseTransport.TcpTimeout(address, timeout_ms)`).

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
replaced (a fresh client is built without re-probing — clients
are stateless configs, so the pool bounds concurrency rather
than pooling keep-alive sockets). `ClickhousePool.new` validates
the per-client config up front (TLS/invalid configs fail there,
not at first acquire). Pair every `acquire` with a `release` on
all paths — e.g. `defer pool.release(move client)` right after
acquire — so a `?` failure cannot leak the slot; a double or
foreign `release` is dropped instead of creating a phantom idle
client. `close_all()` closes the pool: later `acquire` calls
fail with `Connection("pool closed")` and clients released
afterwards are dropped. The pool is a single-owner value (not
shared across tasks) and always uses the direct `std.sys.Net`
path — it cannot ride a `ClickhouseTransport.Fixture`.

## Wire codec (sans-I/O)

- `ClickhouseRequest` / `ClickhouseResponse`: HTTP/1.1 with
  `Host`, `X-ClickHouse-User`/`-Key`/`-Database`,
  `Content-Length` (when a body is present, and `0` for empty `POST` bodies),
  `Connection: close`, chunked decoding, and case-insensitive
  header lookup. `ClickhouseRequest.validate()` enforces token
  method/header names, a `/`-path, and no caller-supplied
  framing headers (`Host`, `Content-Length`,
  `Transfer-Encoding`, `Connection`); `try_to_bytes()` encodes
  with validation, while the infallible `to_bytes()` does not
  validate (kept for compatibility — validate first for
  untrusted input). Response parsing is strict: CRLF-only head
  lines, `HTTP/1.x` + exactly-3-digit status in `100..=599`
  (full multi-word reason captured), token header names, no
  `Transfer-Encoding` + `Content-Length` together, agreeing
  duplicate `Content-Length`s only, digits-only
  `Content-Length`, single final `chunked` transfer coding,
  and validated trailers. `redacted_headers()` replaces the
  key with `<redacted>`; `describe()` never carries it.
- `rewrite_positional_params(sql, params)`: skips `'...'` (with
  `''`/`\'` escapes), `"..."`, `` `...` `` (with `` \` ``
  escapes), `‘...’` curly-quoted strings, `$$...$$` /
  `$tag$...$tag$` dollar-quoted strings, `--`, `//`, and `#`
  line comments, and nested `/*...*/` blocks; fails closed
  (`Query`) on unterminated constructs, stray unquoted `$`,
  NUL, or a count mismatch. Table names for inserts are
  backtick-quoted with `\` and `` ` `` escaped and empty or
  over-segmented names rejected.
- `decode_json_compact(body)` / `decode_json_compact_bytes(bytes)`
  / `decode_json(body)`: ClickHouse encodes `Int64`/`UInt64`
  as JSON strings — those parse back to `Int`/`UInt` by column
  type (unwrapping `Nullable(...)` and `LowCardinality(...)`;
  unsigned string cells accept digits only, so `"+5"` stays
  `Str`), `null` to `Null`, `Bool` from JSON booleans and
  `0`/`1`, `Float32`/`Float64` cells (numbers or strings) to
  `Float`, and everything else to `Str`. A `rows` field that
  disagrees with `data`, missing/non-string `meta`
  name/type, non-array `data`, or non-object rows fail with
  `Protocol`. Client query responses are decoded from the raw
  body bytes, so non-UTF-8 bodies fail instead of corrupting.
- `encode_json_each_row(rows)`: newline-delimited JSON objects
  for `INSERT ... FORMAT JSONEachRow`. Non-finite floats fail
  (`TypeMismatch` — not valid JSON), and non-UTF-8 `Bytes`
  values fail with `TypeMismatch` in both the JSON encoder and
  `encode_param` rather than being lossily coerced.

## Tests

```sh
blood test lib/clickhouse
```

Unit tests pin config/URL redaction, the HTTP codec (including
chunked bodies, framing smuggling guards, and exception codes),
`?` rewriting (comments, dollar/curly quoting, nested blocks),
`JSONCompact` decoding of stringified ints/`Nullable`/
`LowCardinality`/`Bool`/floats/`NULL`, fixture-transport client
round-trips, and regression tests for the audit Must-Fix list
(chunk-size overflow, table-name quoting, `?secure=`
downgrade, timeout validation, password scrubbing before
truncation, `UInt64`→`i64` overflow, IPv6 authorities, URL
validation, pool close/release guards, float/data-integrity
rules). One pool test probes an unhealthy idle client by
dialing `127.0.0.1:9` (nothing listens there, so the probe
fails fast). A live test (gated on
`neotales.test_containers_lite.is_available()`) starts
`clickhouse/clickhouse-server:24.8-alpine` via
`clickhouse_request("blood", "bloodpass", "blooddb")` and
exercises ping, DDL, parameterized insert/select (positional
and named), `insert_json_rows`, delete, drop, and server-error
reporting; when Docker is unavailable it passes vacuously
(asserting only that Docker is unavailable) — treat a green
no-Docker run as "unit tests only". The package declares
`test_deps: [Dep { name: "neotales.test_containers_lite" }]`
for exactly this.
