# neotales.d1

A standalone Cloudflare D1 HTTP REST API v4 client and codec for
Blood: configuration with API-token redaction, a sans-I/O D1 JSON
codec plus HTTP/1.1 framing, and a client over a pluggable
`D1Transport` (fixture for tests, plain TCP for a local endpoint).
This package has **no dependency on `neotales.db`** — it owns its
own value, row, meta, and error types (`D1Value`, `D1Row`,
`D1QueryResult`, `D1RawResult`, `D1Error`). (The thin
`neotales.db.d1` adapter package builds on it for users of the
shared `neotales.db` API.) The live tests additionally use
`neotales.db.sqlite` (declared as a test dependency) to back a
local D1 emulator.

> **Scope / TLS note:** Blood has no TLS transport yet, so the live
> TCP paths (`D1Client.*_tcp`) speak plaintext HTTP and **fail
> closed** with `D1Error.Connection` when the endpoint uses
> `https://` — they never silently downgrade the production
> Cloudflare endpoint to plaintext. Point them at an `http://`
> endpoint (a local emulator or a proxy that terminates TLS), or
> drive the client over your own `D1Transport` implementation. The
> transport-based methods (`execute`, `query`, `query_raw`,
> `batch`, `execute_with_meta`) work with any endpoint string,
> including the default `https://api.cloudflare.com/client/v4`,
> because the transport owns the wire.

## Install

```blood
Package {
    name: "neotales.d1"
    deps: []
}
```

## Types

- `D1Value`: `Null`, `Bool(bool)`, `Int(i64)`, `Float(f64)`,
  `Text(str)`, `Blob(Vec<u8>)`, with `text`/`int`/`bool`/`float`/
  `blob` constructors, `.is_null()`, and `.type_name()` (the
  `"null"`/`"bool"`/`"int"`/`"float"`/`"text"`/`"blob"` tags).
- `D1Row { columns, values }` with `.get`, `.is_null`, `.get_i64`,
  `.get_bool`, `.get_f64`, `.get_str`, `.get_blob`. Typed getters
  fail with `D1Error.TypeMismatch` on the wrong variant (no
  coercion, including `NULL`); a missing column is `NotFound`.
- `D1Meta`: `changes`, `last_row_id`, `rows_read`, `rows_written`,
  `duration`, `served_by_region`, `bookmark` (`Option<str>`),
  `changed_db`, `size_after`.
- `D1ApiError { code, message }` — one `errors[]` entry of a v4
  envelope.
- `D1QueryResult { rows: Vec<D1Row>, meta, success }` for `/query`.
- `D1RawResult { columns, rows: Vec<Vec<D1Value>>, meta, success }`
  for `/raw`, with `.to_rows() -> Vec<D1Row>`.
- `D1Statement { sql, params }` with `.new(sql, params)` and
  `.sql_only(sql)`.
- `D1Error`: `Connection`, `Auth`, `Query`, `NotFound`,
  `ConstraintViolation`, `InvalidConfig`, `TypeMismatch`,
  `Protocol`, each `{ message: str }`, with `.describe()` and
  `.kind()`. Messages never carry the API token.

## Configuration & redaction

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
    .with_timeout_ms(5000u64)
cfg.validate()?
cfg.describe()
// d1 account=account-id database=database-id endpoint=http://127.0.0.1:8787/client/v4 timeout_ms=5000 api_token=<redacted>
```

`D1Config.new(account_id, database_id, api_token)` defaults the
endpoint to `https://api.cloudflare.com/client/v4` and the timeout
to 30000 ms. `validate()` requires non-empty account, database, and
token plus a parseable `http://`/`https://` endpoint with a host.
`describe()`, `D1Client.describe()`, request descriptions, and
every error this package raises redact the token (errors are
additionally scrubbed of any token substring a server might echo
back).

Endpoints parse into `D1Endpoint { scheme, host, port, base_path }`
(port defaults to 80/443; IPv6 literals keep their brackets in the
`Host` header). Path builders:

```blood
cfg.query_path()?  // /client/v4/accounts/<account_id>/d1/database/<database_id>/query
cfg.raw_path()?    // /client/v4/accounts/<account_id>/d1/database/<database_id>/raw
```

## Wire codec (sans-I/O)

`D1Statement.new(sql, params)` / `D1Statement.sql_only(sql)` encode
to `{ "sql": "...", "params": [...] }` with `D1Value` mapped as
`Null`→`null`, `Bool`→`true`/`false`, `Int`→integer, `Float`→number,
`Text`→string, `Blob`→array of byte integers. `encode_batch` emits
a JSON array of such objects. Decoders handle both v4 envelopes —
`/query` (`results` as row objects, column order preserved) and
`/raw` (`results` as `{columns, rows}`) — into `D1QueryResult` /
`D1RawResult` with full `D1Meta`. HTTP failures and envelope
errors map onto `D1Error`: 401/403 → `Auth`, 404 → `NotFound`,
constraint messages → `ConstraintViolation`, 400/other client
errors → `Query`, 5xx → `Connection`, malformed HTTP/envelope
bytes → `Protocol`.

`D1HttpRequest`/`D1HttpResponse` provide HTTP/1.1 framing:
`Content-Length` and `Transfer-Encoding: chunked` bodies,
case-insensitive headers, `Host`, `Authorization: Bearer <token>`,
and an optional `x-d1-bookmark` session header.
`redacted_headers()` and `describe()` never expose the token.

## Sessions & bookmarks

```blood
let client = neotales.d1.D1Client.new(cfg)?
    .with_session(neotales.d1.D1Session.first_primary())
let meta = client.execute_with_meta("INSERT INTO t VALUES (?)", [neotales.d1.D1Value.int(1i64)])?
// client.bookmark() == .Some(.Opaque(meta.meta.bookmark))
```

`D1Bookmark` is `FirstPrimary` (`first-primary`),
`FirstUnconstrained` (`first-unconstrained`), or `Opaque(str)` for a
Cloudflare-issued bookmark. `D1Session.first_primary()`,
`.first_unconstrained()`, `.new(bookmark)`, `.from_bookmark(b)`,
`.bookmark()`, and `.advance(next)` track the current value; the
client attaches it as `x-d1-bookmark` and advances it from every
response's `meta.bookmark` (creating a session when none was set).
That gives read-your-writes consistency within a session against
D1's read replication.

## Client examples

Over a transport (fixture in tests, TCP against an emulator):

```blood
provide { std.sys.Host, neotales.d1.D1Transport.Tcp("127.0.0.1:8787") } {
    let client = neotales.d1.D1Client.new(cfg)?
    client.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT)", [])?
    let rows = client.query("SELECT name FROM t WHERE id = ?", [neotales.d1.D1Value.int(1i64)])?
    let raw = client.query_raw("SELECT id, name FROM t", [])?
    let raw_rows = raw.to_rows()
    let batched = client.batch([
        neotales.d1.D1Statement.new("INSERT INTO t (name) VALUES (?)", [neotales.d1.D1Value.text("a")]),
        neotales.d1.D1Statement.sql_only("SELECT 1"),
    ])?
    let one = client.execute_with_meta("UPDATE t SET name = ? WHERE id = 1", [neotales.d1.D1Value.text("b")])?
    assert one.meta.changes == 1u64
}
```

The `*_tcp` twins (`execute_tcp`, `query_tcp`, `query_raw_tcp`,
`batch_tcp`, `execute_with_meta_tcp`) dial the config endpoint
directly with `std.sys.Net` — no `D1Transport` needed — and fail
closed on `https://` endpoints as described in the scope note.

## Connection pool

A bounded, single-owner pool of `D1Client`s. Clients hold only
their config (and optional session bookmark); there is no socket
to close, so the pool bounds how many clients are checked out at
once and reuses idle ones as-is, session bookmark included:

```blood
provide { std.sys.Host, neotales.d1.D1Transport.Tcp("127.0.0.1:8787") } {
    let pool = neotales.d1.D1Pool.new(
        neotales.d1.D1PoolConfig.new(cfg).with_max_size(2u64))?
    let client = pool.acquire()?
    client.execute("INSERT INTO t (name) VALUES (?)", [neotales.d1.D1Value.text("a")])?
    pool.release(move client)
    // A later acquire() reuses the idle client.
    pool.close_all()
}
```

Default: `max_size` 4. At capacity, `acquire` fails with
`Connection("pool exhausted")` instead of blocking. The pool is
a single-owner value (not shared across tasks), and a pooled
client keeps its session bookmark across release/acquire.

## Local emulator testing

```sh
blood test lib/d1
```

The live suite (`src/d1_live_tests.blood`) serves real D1 v4
envelopes from a `std.sys.Net` listener on `127.0.0.1:0` backed by
`neotales.db.sqlite.SqliteConnection.open_memory()`: it validates
`Authorization: Bearer <token>` (401 + error envelope on mismatch),
routes `/query` and `/raw` for single and batch statements, and
returns authentic `results`/`meta` (including advancing bookmarks).
Against it, the tests cover auth failure, DDL, parameterized CRUD
across every `D1Value` type, `batch()`, `query_raw()`,
`INSERT ... RETURNING ...`, `execute_with_meta()` changes /
last_row_id / bookmark advancement, and SQL/constraint error
mapping — plus the same flows through `D1Transport.Tcp`. Unit
tests (`src/d1_tests.blood`) pin config/endpoint handling, token
redaction, JSON encoding for every variant, both envelope
decoders, HTTP status mapping, HTTP/1.1 chunked and content-length
parsing, and HTTPS fail-closed behavior.
