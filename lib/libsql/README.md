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
> `LibsqlError.Connection` in `LibsqlClient.new` (and in
> `LibsqlPool.new`) until `tls.io` is wired. A TLS endpoint is
> never silently downgraded to plaintext. The WebSocket Hrana
> transport and embedded replicas are not implemented; `ws://` /
> `wss://` URLs only select the TLS/plaintext flavour for the
> HTTP pipeline endpoint, and server `ws://` baton redirects are
> rejected.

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
echoes the URL. URLs longer than 2048 bytes are rejected, as is
any URL, host, base path (must be empty or `/`-prefixed), or auth
token (max 8192 bytes) containing ASCII control bytes, DEL,
spaces, or backslashes — HTTP/1.1 request-line/header injection
is refused in `LibsqlUrl.parse`, `LibsqlConfig.validate`, and
defensively inside `build_http_request` (which is fallible for
this reason). Ports must be plain ASCII decimal in `1..=65535`;
a leading `+` is rejected.

Plaintext endpoints have two further restrictions (enforced by
`validate()`, hence by `LibsqlClient.new` and `LibsqlPool.new`):

- The host must be an IP literal (v4 dotted quad or v6) or
  `localhost`. This package does **not** resolve DNS names: the
  dial path uses `std.sys.SocketAddr` IP literals only (with
  `localhost` mapped to `127.0.0.1`). `std.sys.Dns` exists, but
  adding it (or `std.sys.Clock` / `std.sys.Poll`) to this
  package's effect row would be a breaking change for
  `neotales.db.libsql`, whose wrappers declare only
  `std.sys.Net`; name resolution is therefore documented here
  rather than silently failing at dial time. TLS configs may
  still carry DNS hostnames (they fail closed for TLS today).
- A bearer token over plaintext is refused unless the host is
  numeric loopback (`127.0.0.0/8`, `::1`) or `localhost` — the
  token is never sent in the clear to a remote host.

The auth token is used only for the `Authorization: Bearer`
header. It is always rendered as `<redacted>` in `describe()`
and in the `Show` rendering of `LibsqlConfig`, and it never
appears in any error raised here: HTTP status errors carry only
the numeric status, and server error free-text messages are
discarded wholesale (only the structured server error `code` is
carried — see Errors). The `auth_token` field itself remains
`pub` for compatibility with `neotales.db.libsql`; treat a
config holding a token as a secret-bearing value.

`timeout_ms` (default `30000u64`) bounds the TCP connect exactly
(passed to `Net.connect`). `std.sys.Net` exposes no read/write
deadline operation, so reads run on a non-blocking socket bounded
by an idle-attempt budget scaled from `timeout_ms` (reset
whenever bytes arrive, hard-capped): a silent or slowloris peer
fails with `Connection("libsql read timed out")` instead of
blocking forever. Writes use a single blocking `send` of the
(one pipeline) request.

`LibsqlConfig` constructors and builders: `new(host, port)`,
`from_url(url)`, `with_tls`, `with_base_path`, `with_auth_token`,
`with_timeout_ms`, `with_hrana_version` (default
`HranaVersion.V2`), plus `validate()`, `describe()`,
`host_header()`, and `pipeline_path()`. The builders cannot fail;
injection/length/loopback rules are enforced by `validate()`
(and again by `build_http_request` at send time), so mutate
fields freely but expect `new`/`validate` to reject bad values.

## Values, rows, and results

- `HranaValue` — `Null`, `Int(i64)`, `Float(f64)`, `Text(str)`,
  `Blob(Vec<u8>)`, with constructors `null()`, `int(n)`,
  `bool(b)` (stored as `Int(1)`/`Int(0)` — libSQL has no boolean
  type, and booleans read back as integers), `float(x)`,
  `text(s)`, `blob(bytes)`, plus `is_null()` and `type_name()`.
  Non-finite floats (`NaN`, `Infinity`, `-Infinity`) are rejected
  at encode time with `InvalidConfig` (via the fallible
  `encode_value` / `to_value` / `to_json` chain) — they have no
  JSON representation.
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
and fails closed for TLS; it does not dial. All operations are
declared `needs { std.sys.Net }` and return `LibsqlError` on
failure — `std.sys.Host` at the root provides the live layers.

Public API:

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
  rolls back. The bookkeeping steps are stripped from the
  returned results; a short or holey step-result list is a
  `Protocol` failure, not a silently shortened result.
- `sequence(sql) -> ()` — Hrana `sequence` (a `;`-separated script
  with no results), then `close`.
- `begin() -> LibsqlTransaction` — sends `BEGIN` *without* `close`
  and keeps the returned Hrana `baton`, plus any advertised
  `base_url`. A `BEGIN` response without a baton (or with the
  wrong number of results) fails with `Protocol` — there is no
  silent autocommit fallback. If the advertised `base_url` is
  rejected, the just-opened session is closed best-effort before
  the error surfaces.

Every operation verifies that the response carries exactly the
expected number of results and that *no* result — including the
trailing `close` — is an error.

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
("libsql transaction is closed"). `tx.base_url()` exposes the
refreshed session state: every response's advertised `base_url`
is validated and adopted mid-transaction (exact-scheme,
same-host/same-port plaintext only — `ws://`, cross-origin, and
TLS redirects fail closed and poison the transaction), and
`tx.baton()` returns the current session baton (treat it as a
credential; `Show` for `LibsqlTransaction` renders it
`<redacted>`). The baton lifecycle is strict: a mid-transaction
response with no baton, a transport/protocol failure, or a
rejected redirect poisons the transaction (`is_closed()`,
no stale-baton reuse) instead of silently continuing in
autocommit.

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

Defaults: `max_size` 4, `validate_on_acquire` true.
`LibsqlPool.new` validates the whole config up front (including
failing closed for TLS) rather than deferring to the first
`acquire`. At capacity, `acquire` fails with
`Connection("pool exhausted")` instead of blocking. Because
clients are stateless clones of one endpoint config, a failed
validate-on-acquire probe drains the idle list and **fails fast
with the probe error** — it does not probe every identical idle
clone nor hand out an un-probed client. The pool is a
single-owner value (not shared across tasks).

## Wire format (`wire.blood`)

Pure-Blood, sans-I/O Hrana pipeline codec plus HTTP/1.1 framing:

- Typed values: `Null` ↔ `{"type":"null"}` (a `value` payload on
  a null is malformed); `Bool` → integer `"1"`/`"0"` (via
  `HranaValue.bool`); `Int` ↔ string-encoded i64 (exact at the
  extremes, including `i64::MIN`); `Float` ↔
  `{"type":"float","value":<number>}` with non-finite values
  rejected on both encode (`InvalidConfig`) and decode
  (`Protocol`); `Text` ↔ text; `Blob` ↔ standard base64 in the
  `base64` field only (unpadded server output is accepted;
  half-padded input like `"ab="` is rejected).
- Requests: `PipelineRequest { baton, requests }` of
  `StreamRequest.Execute(Stmt) | .Batch(Batch) | .Sequence(sql) |
  .Close`; `Stmt { sql, args, want_rows }`; `BatchStep {
  condition, stmt }` with `BatchCond.Ok(step) | .Error(step) |
  .Not(cond) | .And(conds) | .Or(conds) | .IsAutocommit`.
  Encoding is fallible (`fails { LibsqlError }`) for non-finite
  float arguments.
- Responses: `PipelineResponse { baton, base_url, results }` of
  `StreamResult.Ok(StreamResponse) | .Error(HranaError)`;
  `StmtResult { columns, rows, affected_row_count,
  last_insert_rowid }` converts `cols` + `rows` into
  `HranaRow`s. Decoding is strict: `results`, `cols`, `rows`,
  `affected_row_count`, `last_insert_rowid`, batch condition
  `step`s, and batch `step_results`/`step_errors` (parallel
  lengths) are required and well-typed; column names must be
  strings, row widths must match the column count, and
  `baton`/`base_url`/`type` must be strings (or `null` where
  nullable) — violations are `Protocol`, never silent defaults
  or coercions. `parse_pipeline_response_bytes` parses response
  bytes with strict UTF-8 (invalid UTF-8 is `Protocol`, never
  lossy-repaired) and is what the transport uses.
  `HranaError.to_libsql_error()` maps `SQLITE_CONSTRAINT*`
  **codes only** to `LibsqlError.ConstraintViolation` (carrying
  the server `code`) and everything else to
  `LibsqlError.Query`. The server free-text message is
  discarded, not forwarded.
- HTTP/1.1: `build_http_request` (`POST`, Host, JSON content
  type/length, optional Bearer header, `Connection: close`;
  fallible on injection bytes) and `parse_http_response`
  (case-insensitive headers). Framing is strict: exactly 3-digit
  statuses in `100..=599` with the full reason phrase preserved,
  no leading `+` numbers, no whitespace before header names or
  colons, the earliest head terminator wins, duplicate
  `Transfer-Encoding` headers and any `Transfer-Encoding` +
  `Content-Length` combination are rejected, only the exact
  token `chunked` is accepted as a transfer coding, duplicate
  `Content-Length` headers must agree, trailing bytes past the
  framed body are rejected, and chunked bodies require strict
  CRLF framing ending in `0\r\n` + trailers + a blank line.
  Bodies are capped at `MAX_RESPONSE_BYTES` (16 MiB) and heads
  at `MAX_HEAD_BYTES` (64 KiB). Non-2xx statuses map via
  `http_status_error` (401/403 → `Connection`, 400 → `Query`,
  other 4xx/5xx → `Connection`) without echoing the body; the
  transport stops reading as soon as a non-2xx status line is
  seen, so error bodies are never buffered.

## Hrana HTTP vs WebSocket / replicas / TLS

- **HTTP pipeline (implemented):** stateless request/response over
  HTTP/1.1; each pipeline is independent, sessions continue only
  via the explicit `baton`. v2 and v3 share the shapes used here;
  `HranaVersion` only selects `/v2/pipeline` vs `/v3/pipeline`.
- **WebSocket Hrana (not implemented):** the same `StreamRequest` /
  `StreamResponse` JSON travels over one long-lived WS connection
  in the upstream clients. `ws://`/`wss://` URLs are accepted by
  the parser (for scheme/ports/TLS bookkeeping) but still speak
  the HTTP pipeline; there is no WS upgrade, and `ws://` baton
  redirects are rejected outright.
- **Embedded replicas (not implemented):** no local SQLite file,
  replication log, or read-your-writes replica state — every
  statement goes to the server.
- **TLS (fail-closed):** `libsql://`, `https://`, and `wss://`
  endpoints are rejected at client **and pool** construction
  with `LibsqlError.Connection` ("TLS requires tls.io; use a
  plaintext http endpoint") because `tls.io` is not wired yet.
  A TLS endpoint is never silently downgraded to plaintext.
  Direct a plaintext `http://` endpoint at a local `sqld` (for
  example the `ghcr.io/tursodatabase/libsql-server` container on
  its mapped loopback port) for development and tests. Plaintext
  hosts must be IP literals or `localhost` (no DNS resolution —
  see Configuration); bearer tokens over plaintext require a
  loopback host.

## Errors

All failures are `LibsqlError`: `InvalidConfig` for URL / config
validation (including injection bytes, length caps, non-loopback
plaintext bearers, and non-finite floats at encode time);
`Connection` for dial/send/read failures and timeouts, TLS
fail-closed, non-2xx HTTP statuses, and closed/poisoned
transactions; `Query` / `ConstraintViolation` (with the server
`code` when sent, and a fixed generic message — the server's
free-text message is never forwarded) mapped from Hrana server
errors; `Protocol` for malformed Hrana values and pipeline
payloads (including invalid UTF-8 and malformed HTTP framing
surfaced as `Connection`); `TypeMismatch` / `NotFound` from
`HranaRow` getters. `describe()` and `kind()` render/log a
failure without ever containing the auth token, the request URL,
or a response body. `Show` renderings of `LibsqlConfig` and
`LibsqlTransaction` redact the token and baton.

## Tests

- `src/libsql_tests.blood` — unit tests: URL/config parsing,
  CRLF/CTL injection rejection (URL, token, host, base path,
  `base_url` redirects, and `build_http_request`), length caps,
  plaintext loopback/DNS-name rules, token/baton redaction in
  `Show`/`describe`, `HranaValue` constructors and row getters,
  value round-trips (including `i64::MIN`/`MAX`, non-finite
  float rejection, half-padded base64, strict null/blob shapes),
  pipeline request/response codecs with strict required-field
  decoding, batch/error mapping (code-only constraint
  classification, server-message scrubbing, trailing `close`
  errors), HTTP framing (Bearer/no-Bearer, `Content-Length`,
  chunked, duplicate/conflicting headers, strict chunked CRLF,
  status-line rules, earliest head terminator), baton-redirect
  same-origin rules (including `ws://` rejection), `begin()`
  baton requirements and transaction poisoning, pool validation
  (config/TLS fail-closed in `new`, fail-fast probe in
  `acquire`, exhaustion and reuse), error kinds/descriptions,
  and TLS fail-closed.
- `src/libsql_live_tests.blood` — live test against
  `ghcr.io/tursodatabase/libsql-server:latest` via
  `neotales.test_containers_lite.libsql_request()`, tagged
  `@tag("live")`: run it explicitly with
  `blood test lib/libsql/ --tag live` on a Docker host, or
  exclude it with `--skip-tag live`. A live-selected run without
  Docker fails rather than passing vacuously. It always stops
  the container, with a readiness retry loop: `SELECT 1`, DDL,
  parameterized CRUD over every `HranaValue` type, `RETURNING`,
  constraint-violation recovery, atomic `batch()` (including
  rollback on a failing step), and baton transactions (commit
  and rollback).
