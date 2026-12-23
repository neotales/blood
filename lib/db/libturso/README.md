# neotales.db.libturso

Remote libSQL/Turso support for `neotales.db`, spoken over the
Hrana HTTP pipeline (`/v2/pipeline`, `/v3/pipeline`) with plain
HTTP/1.1 on `std.sys.Net` TCP connections. SQLite-compatible DDL,
`?` placeholders, and the `_neotales_migrations` table come from
`neotales.db`'s `Dialect.Libturso`; this package is the wire client
and the `Db` service layer.

> **Scope:** one short-lived HTTP connection per pipeline request,
> plaintext `http://` endpoints only today. TLS endpoints
> (`libsql://`, `https://`, `wss://`) fail closed with
> `DbError.Connection` in `LibtursoClient.new` until `tls.io` is
> wired — the same stance as `neotales.db.postgres`. A TLS endpoint
> is never silently downgraded to plaintext. The WebSocket Hrana
> transport and embedded replicas are not implemented; `ws://` /
> `wss://` URLs only select the TLS/plaintext flavour for the HTTP
> pipeline endpoint.

## Install

```blood
Package {
    name: "neotales.db.libturso"
    deps: [
        Dep { name: "neotales.db" }
    ]
    test_deps: [
        Dep { name: "neotales.test_containers_lite" }
    ]
}
```

All declarations live in `namespace neotales.db.libturso`.

## Configuration

```blood
let cfg = neotales.db.libturso.LibtursoConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.db.libturso.HranaVersion.V3)
let described = cfg.describe()
// "http://127.0.0.1:8080 hrana=v3 timeout_ms=5000 auth=<redacted>"
```

URL spellings accepted by `LibtursoUrl.parse` /
`LibtursoConfig.from_url`:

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
rejected with a generic `InvalidConfig` that never echoes the URL.

The auth token is used only for the `Authorization: Bearer`
header. It is always rendered as `<redacted>` in `describe()` and
never appears in any error this package raises (HTTP status errors
carry only the numeric status).

`LibtursoConfig` constructors and builders: `new(host, port)`,
`from_url(url)`, `with_tls`, `with_base_path`, `with_auth_token`,
`with_timeout_ms` (default `30000u64`), `with_hrana_version`
(default `HranaVersion.V2`), plus `validate()`, `describe()`,
`host_header()`, and `pipeline_path()`.

## Client

`LibtursoClient` is stateless (config only): each operation is one
pipeline request on its own connection, sent with
`Connection: close`. `LibtursoClient.new(cfg)` validates the config
and fails closed for TLS; it does not dial.

```blood
provide { std.sys.Host } {
    let client = neotales.db.libturso.LibtursoClient.new(
        neotales.db.libturso.LibtursoConfig.from_url("http://127.0.0.1:8080")?,
    )?

    client.execute("CREATE TABLE \"items\" (\"id\" INTEGER PRIMARY KEY, \"name\" TEXT)", [])?
    client.execute(
        "INSERT INTO \"items\" (\"id\", \"name\") VALUES (?, ?)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")],
    )?
    let rows = client.query("SELECT \"id\", \"name\" FROM \"items\"", [])?
    assert rows.rows[0].clone().get_str("name")? == "widget"
}
```

Public API:

- `execute(sql, params) -> QueryResult` — Hrana `execute` with
  `want_rows: false`, then `close`.
- `query(sql, params) -> QueryResult` — Hrana `execute` with
  `want_rows: true`, then `close`. `RETURNING` rows come back here.
- `batch(statements) -> Vec<QueryResult>` — one atomic server-side
  Hrana `batch`: `BEGIN`, each statement conditioned on the
  previous step succeeding (`{"type":"ok","step":N}`), `COMMIT`,
  and a `ROLLBACK` conditioned on the commit not succeeding. A
  failing step fails the whole batch with the mapped error and the
  server rolls back. The bookkeeping steps are stripped from the
  returned results.
- `sequence(sql) -> ()` — Hrana `sequence` (a `;`-separated script
  with no results), then `close`.
- `begin() -> LibtursoTransaction` — sends `BEGIN` *without*
  `close` and keeps the returned Hrana `baton` (and advertises
  `base_url` host/port when the server sends a plaintext one).

### Transactions

Batons are single-use: every response carries the next baton, and
the transaction always continues with the freshest one.

```blood
let tx = client.begin()?
tx.execute("INSERT INTO \"items\" (\"id\") VALUES (?)", [neotales.db.Value.int(2i64)])?
let seen = tx.query("SELECT \"name\" FROM \"items\" WHERE \"id\" = ?", [neotales.db.Value.int(2i64)])?
tx.commit()?     // COMMIT + close on the baton; tx is now closed
tx.rollback()?   // alternative: ROLLBACK + close
```

Using a transaction after `commit`/`rollback` fails with
`DbError.Connection` ("libturso transaction is closed").

## The `Db` service layer

```blood
provide { std.sys.Host, neotales.db.libturso.LibtursoDb(cfg) } {
    assert neotales.db.Db.dialect() == .Libturso
    let runner = neotales.db.MigrationRunner.new(.Libturso)
    let applied = runner.apply_all([migration])?
    let rows = neotales.db.Db.query("SELECT 1 AS one", [])?
}
```

`pub layer LibtursoDb(config): neotales.db.Db needs { std.sys.Net }
fails { neotales.db.DbError }` — constructing the layer validates
the config and fails closed for TLS endpoints, exactly like
`LibtursoClient.new`. `execute` discards `RETURNING` rows (per the
`Db` service contract); use `query` to keep them. Because the
layer executes one statement per pipeline request, migration
`up_sql`/`down_sql` scripts should hold a single statement each.

## Wire format (`wire.blood`)

Pure-Blood, sans-I/O Hrana pipeline codec plus HTTP/1.1 framing:

- Typed values: `Null` ↔ `{"type":"null"}`; `Bool` → integer
  `"1"`/`"0"` (libSQL has no bool type — it reads back as
  `Int(1)`/`Int(0)`); `Int` ↔ string-encoded i64;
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
  `neotales.db.Row`s. `HranaError.to_db_error()` maps
  `SQLITE_CONSTRAINT*` codes (or "constraint" messages) to
  `DbError.ConstraintViolation` and everything else to
  `DbError.Query`.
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
  `DbError.Connection` ("TLS requires tls.io; use a plaintext http
  endpoint") because `tls.io` is not wired yet, matching
  `neotales.db.postgres`. Direct a plaintext `http://` endpoint at
  a local `sqld` (for example the
  `ghcr.io/tursodatabase/libsql-server` container on its mapped
  loopback port) for development and tests.

## Errors

All failures are `neotales.db.DbError`: `InvalidConfig` for URL /
config validation, `Connection` for dial/send/read failures, TLS
fail-closed, non-2xx HTTP statuses, and closed transactions;
`ConstraintViolation` / `Query` mapped from Hrana server errors;
`Query` for malformed Hrana values and pipeline payloads. Error
messages never contain the auth token, the request URL, or a
response body.

## Tests

- `src/libturso_tests.blood` — unit tests: URL/config parsing,
  token redaction, Hrana value round-trips (including i64 extremes
  and unpadded blob base64), pipeline request/response codecs,
  HTTP framing (Bearer/no-Bearer, `Content-Length`, chunked,
  status mapping), layer wiring and TLS fail-closed.
- `src/libturso_live_tests.blood` — live tests against
  `ghcr.io/tursodatabase/libsql-server:latest` via
  `neotales.test_containers_lite.libsql_request()`, gated on
  `is_available()`, always stopping the container, with a readiness
  retry loop: `SELECT 1`, DDL, parameterized CRUD over every
  `Value` type, `RETURNING`, atomic `batch()` (including rollback
  on a failing step), baton transactions (commit and rollback),
  and `MigrationRunner` (`apply_all`/`applied`/`status`/`rollback`)
  through the `LibtursoDb` layer.
