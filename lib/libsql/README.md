# neotales.libsql

A standalone Hrana v2/v3 HTTP client and codec for libSQL/Turso
servers, speaking the Hrana HTTP pipeline (`/v2/pipeline`,
`/v3/pipeline`) with plain HTTP/1.1 on `std.sys.Net` TCP
connections. This package has **zero dependency on `neotales.db`**:
its values (`HranaValue`), rows (`HranaRow`), results
(`HranaResult`), statements (`HranaStatement`), config
(`LibsqlConfig`), and errors (`LibsqlError`) are its own. Use
`neotales.db.libsql` on top of this package to plug libSQL into the
`neotales.db.Db` service.

> **Scope:** one short-lived HTTP connection per pipeline request,
> plaintext `http://` endpoints only today. TLS endpoints
> (`libsql://`, `https://`, `wss://`) fail closed with
> `LibsqlError.Connection` in `LibsqlClient.new` until `tls.io` is
> wired. A TLS endpoint is never silently downgraded to plaintext.
> The WebSocket Hrana transport and embedded replicas are not
> implemented; `ws://` / `wss://` URLs only select the
> TLS/plaintext flavour for the HTTP pipeline endpoint.

## Install

```blood
Package {
    name: "neotales.libsql"
    deps: []
    test_deps: [
        Dep { name: "neotales.test_containers_lite" }
    ]
}
```

All declarations live in `namespace neotales.libsql`.

## Configuration

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
let described = cfg.describe()
// "http://127.0.0.1:8080 hrana=v3 timeout_ms=5000 auth=<redacted>"
```

URL spellings accepted by `LibsqlUrl.parse` /
`LibsqlConfig.from_url`:

| Scheme | TLS | Default port |
| --- | --- | --- |
| `libsql://host[:port]` | yes (normalized to HTTPS) | 443 |
| `https://host[:port]` | yes | 443 |
| `http://host[:port]` | no | 80 |
| `ws://host[:port]` | no | 80 |
| `wss://host[:port]` | yes | 443 |

An explicit port and an optional base path are preserved
(`https://host:8443/api/` → base path `/api`, pipeline at
`/api/v2/pipeline`). Userinfo, query strings, and fragments are
rejected with a generic `LibsqlError.InvalidConfig` that never
echoes the URL.

The auth token is used only for the `Authorization: Bearer`
header. It is always rendered as `<redacted>` in `describe()` and
never appears in any error raised here (HTTP status errors carry
only the numeric status).

`LibsqlConfig` constructors and builders: `new(host, port)`,
`from_url(url)`, `with_tls`, `with_base_path`, `with_auth_token`,
`with_timeout_ms` (default `30000u64`), `with_hrana_version`
(default `HranaVersion.V2`), plus `validate()`, `describe()`,
`host_header()`, and `pipeline_path()`.

## Values, rows, and results

- `HranaValue` — `Null`, `Int(i64)`, `Float(f64)`, `Text(str)`,
  `Blob(Vec<u8>)`, with constructors `null()`, `int(n)`,
  `bool(b)` (stored as `Int(1)`/`Int(0)` — libSQL has no boolean
  type, and booleans read back as integers), `float(x)`,
  `text(s)`, `blob(bytes)`, plus `is_null()` and `type_name()`.
- `HranaRow` — `columns` parallel to `values`; typed getters
  `get`, `is_null`, `get_i64`, `get_f64`, `get_str`, `get_blob`
  failing with `LibsqlError.NotFound` (absent column) or
  `LibsqlError.TypeMismatch` (wrong variant, including `NULL`).
- `HranaResult` — `columns`, `rows`, `affected_row_count`,
  `last_insert_rowid`.
- `HranaStatement` — `sql` + `args`, built with
  `HranaStatement.new(sql, args)` for `batch()`.

## Client

`LibsqlClient` is stateless (config only): each operation is one
pipeline request on its own connection, sent with
`Connection: close`. `LibsqlClient.new(cfg)` validates the config
and fails closed for TLS; it does not dial.

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(
        neotales.libsql.LibsqlConfig.from_url("http://127.0.0.1:8080")?,
    )?

    client.execute("CREATE TABLE \"items\" (\"id\" INTEGER PRIMARY KEY, \"name\" TEXT)", [])?
    client.execute(
        "INSERT INTO \"items\" (\"id\", \"name\") VALUES (?, ?)",
        [neotales.libsql.HranaValue.int(1i64), neotales.libsql.HranaValue.text("widget")],
    )?
    let rows = client.query("SELECT \"id\", \"name\" FROM \"items\"", [])?
    assert rows.rows[0].clone().get_str("name")? == "widget"
}
```

Public API (all returning `LibsqlError` on failure):

- `execute(sql, params) -> HranaResult` — Hrana `execute` with
  `want_rows: false`, then `close`.
- `query(sql, params) -> HranaResult` — Hrana `execute` with
  `want_rows: true`, then `close`. `RETURNING` rows come back here.
- `batch(statements: Vec<HranaStatement>) -> Vec<HranaResult>` —
  one atomic server-side Hrana `batch`: `BEGIN`, each statement
  conditioned on the previous step succeeding
  (`{"type":"ok","step":N}`), `COMMIT`, and a `ROLLBACK`
  conditioned on the commit not succeeding. A failing step fails
  the whole batch with the mapped `LibsqlError` and the server
  rolls back. The bookkeeping steps are stripped from the returned
  results.
- `sequence(sql) -> ()` — Hrana `sequence` (a `;`-separated script
  with no results), then `close`.
- `begin() -> LibsqlTransaction` — sends `BEGIN` *without* `close`
  and keeps the returned Hrana `baton` (and advertises `base_url`
  host/port when the server sends a plaintext one).

### Transactions

Batons are single-use: every response carries the next baton, and
the transaction always continues with the freshest one.

```blood
let tx = client.begin()?
tx.execute("INSERT INTO \"items\" (\"id\") VALUES (?)", [neotales.libsql.HranaValue.int(2i64)])?
let seen = tx.query("SELECT \"name\" FROM \"items\" WHERE \"id\" = ?", [neotales.libsql.HranaValue.int(2i64)])?
tx.commit()?     // COMMIT + close on the baton; tx is now closed
tx.rollback()?   // alternative: ROLLBACK + close
```

Using a transaction after `commit`/`rollback` (check with
`tx.is_closed()`) fails with `LibsqlError.Connection`
("libsql transaction is closed"). `tx.baton()` and `tx.base_url()`
expose the refreshed session state.

## Connection pool

A bounded, single-owner pool of `LibsqlClient`s. Clients are
stateless (config only — each operation is one short-lived
pipeline request), so the pool bounds how many clients are
checked out at once and reuses idle ones:

```blood
provide { std.sys.Host } {
    let pool = neotales.libsql.LibsqlPool.new(
        neotales.libsql.LibsqlPoolConfig.new(cfg).with_max_size(2u64))?
    let client = pool.acquire()?
    client.execute("INSERT INTO \"items\" (\"name\") VALUES (?)", [neotales.libsql.HranaValue.text("widget")])?
    pool.release(move client)
    // A later acquire() reuses the idle client after a
    // SELECT 1 validation probe (validate_on_acquire, default on).
    pool.close_all()
}
```

Defaults: `max_size` 4, `validate_on_acquire` true. At capacity,
`acquire` fails with `Connection("pool exhausted")` instead of
blocking; unhealthy idle clients are transparently discarded
and replaced. The pool is a single-owner value (not shared
across tasks).

## Wire format (`wire.blood`)

Pure-Blood, sans-I/O Hrana pipeline codec plus HTTP/1.1 framing:

- Typed values: `Null` ↔ `{"type":"null"}`; `Bool` → integer
  `"1"`/`"0"` (via `HranaValue.bool`); `Int` ↔ string-encoded i64;
  `Float` ↔ `{"type":"float","value":<number>}`; `Text` ↔ text;
  `Blob` ↔ standard base64 (unpadded server output is accepted on
  decode).
- Requests: `PipelineRequest { baton, requests }` of
  `StreamRequest.Execute(Stmt) | .Batch(Batch) | .Sequence(sql) |
  .Close`; `Stmt { sql, args, want_rows }`; `BatchStep {
  condition, stmt }` with `BatchCond.Ok(step) | .Error(step) |
  .Not(cond) | .And(conds) | .Or(conds) | .IsAutocommit`.
- Responses: `PipelineResponse { baton, base_url, results }` of
  `StreamResult.Ok(StreamResponse) | .Error(HranaError)`;
  `StmtResult { columns, rows, affected_row_count,
  last_insert_rowid }` converts `cols` + `rows` into
  `HranaRow`s. `HranaError.to_libsql_error()` maps
  `SQLITE_CONSTRAINT*` codes (or "constraint" messages) to
  `LibsqlError.ConstraintViolation` (carrying the server `code`)
  and everything else to `LibsqlError.Query`.
- HTTP/1.1: `build_http_request` (`POST`, Host, JSON content
  type/length, optional Bearer header, `Connection: close`) and
  `parse_http_response` (`Content-Length` and chunked bodies,
  case-insensitive headers). Non-2xx statuses map via
  `http_status_error` (401/403 → `Connection`, 400 → `Query`,
  other 4xx/5xx → `Connection`) without echoing the body.

## Hrana HTTP vs WebSocket / replicas / TLS

- **HTTP pipeline (implemented):** stateless request/response over
  HTTP/1.1; each pipeline is independent, sessions continue only
  via the explicit `baton`. v2 and v3 share the shapes used here;
  `HranaVersion` only selects `/v2/pipeline` vs `/v3/pipeline`.
- **WebSocket Hrana (not implemented):** the same `StreamRequest` /
  `StreamResponse` JSON travels over one long-lived WS connection
  in the upstream clients. `ws://`/`wss://` URLs are accepted by
  the parser (for scheme/ports/TLS bookkeeping) but still speak
  the HTTP pipeline; there is no WS upgrade.
- **Embedded replicas (not implemented):** no local SQLite file,
  replication log, or read-your-writes replica state — every
  statement goes to the server.
- **TLS (fail-closed):** `libsql://`, `https://`, and `wss://`
  endpoints are rejected at client construction with
  `LibsqlError.Connection` ("TLS requires tls.io; use a plaintext
  http endpoint") because `tls.io` is not wired yet. A TLS
  endpoint is never silently downgraded to plaintext. Direct a
  plaintext `http://` endpoint at a local `sqld` (for example the
  `ghcr.io/tursodatabase/libsql-server` container on its mapped
  loopback port) for development and tests.

## Errors

All failures are `LibsqlError`: `InvalidConfig` for URL / config
validation; `Connection` for dial/send/read failures, TLS
fail-closed, non-2xx HTTP statuses, and closed transactions;
`ConstraintViolation` / `Query` (with the server `code` when sent)
mapped from Hrana server errors; `Protocol` for malformed Hrana
values and pipeline payloads; `TypeMismatch` / `NotFound` from
`HranaRow` getters. `describe()` and `kind()` render/log a failure
without ever containing the auth token, the request URL, or a
response body.

## Tests

- `src/libsql_tests.blood` — unit tests: URL/config parsing, token
  redaction, `HranaValue` constructors and row getters, value
  round-trips (including i64 extremes and unpadded blob base64),
  pipeline request/response codecs, batch/error mapping, HTTP
  framing (Bearer/no-Bearer, `Content-Length`, chunked, status
  mapping), error kinds/descriptions, and TLS fail-closed.
- `src/libsql_live_tests.blood` — live test against
  `ghcr.io/tursodatabase/libsql-server:latest` via
  `neotales.test_containers_lite.libsql_request()`, gated on
  `is_available()`, always stopping the container, with a readiness
  retry loop: `SELECT 1`, DDL, parameterized CRUD over every
  `HranaValue` type, `RETURNING`, constraint-violation recovery,
  atomic `batch()` (including rollback on a failing step), and
  baton transactions (commit and rollback).
