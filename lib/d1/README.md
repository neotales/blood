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
> because the transport owns the wire. Two cautions: the bare
> `D1Transport.Tcp(address)` layer cannot see your config's
> scheme and will happily send the bearer token in plaintext to
> `address` — prefer `D1Transport.TcpForConfig(address, cfg)`,
> which refuses `https://` configs, or keep the client on an
> `http://` endpoint. And the TCP paths dial IP literals only
> (no DNS resolution: `http://localhost` parses as an endpoint
> but fails when dialed). `timeout_ms` is enforced: it is the
> exact connect timeout, and it bounds total non-blocking
> send/read waiting on the TCP paths.

## Install

Add it to your package's dependencies:

```blood
Package {
    name: "my-app"
    deps: [
        Dep { name: "neotales.d1" }
    ]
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
to 30000 ms. `validate()` requires:
- account and database ids that are single safe path segments
  (non-empty; no `.`, `%`, `;`, `:`, `@`, `/`, `\`, `?`, `#`,
  whitespace, or control/non-ASCII bytes — so `..`, `%2e%2e`,
  and `%2f` traversal spellings are rejected);
- a non-empty API token of printable ASCII with no whitespace
  or control characters (it lands in an `Authorization` header,
  so CR/LF would inject headers — validation rejects it);
- `timeout_ms >= 1`;
- a parseable `http://`/`https://` endpoint with a host (the
  parser also rejects userinfo `@`, `?`/`#` in the base path,
  trailing junk after a bracketed IPv6 literal, and non-digit
  or `+`-prefixed ports).

`query_path()`/`raw_path()` re-validate the ids even when called
directly on an unvalidated config. `describe()`,
`D1Client.describe()`, request descriptions, and every error this
package raises redact the token (errors are additionally scrubbed
of any token substring — including its percent-encoded form — a
server might echo back); `describe()` also redacts any userinfo
left in an unvalidated `endpoint` string.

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
`Text`→string, `Blob`→array of byte integers. `encode_statement` /
`encode_query` / `encode_batch` are checked encoders: they fail
with `InvalidConfig` on a non-finite `Float` (`NaN`/`±Infinity` —
the legacy infallible `value_to_json` renders those as the strings
`"NaN"`/`"Infinity"` instead of silently becoming `null`) and on
an `Int` outside `±9007199254740991`, which Cloudflare's
JavaScript runtime would silently round. `encode_batch` emits
a JSON array of such objects. Decoders handle both v4 envelopes —
`/query` (`results` as row objects, column order preserved) and
`/raw` (`results` as `{columns, rows}`) — into `D1QueryResult` /
`D1RawResult` with full `D1Meta`, and fail closed (`Protocol`) on
a missing/non-array `result`, a missing `meta`/`meta.changes`, a
non-array `results`, or a `/raw` row whose width differs from the
columns. Inbound JSON values decode back through `json_to_value`:
non-empty arrays of byte integers become `Blob`, while the empty
array, other arrays, and objects fall back to `Text` holding their
JSON text (a byte-array `Blob` is therefore indistinguishable from
a JSON integer array on the way back in — the documented
heuristic of this codec). HTTP failures and envelope
errors map onto `D1Error` status-first: 401/403 → `Auth`, 404 →
`NotFound`, 429 and 5xx → `Connection`; only after those checks
does message text matter (locked/overloaded databases →
`Connection`, constraint messages → `ConstraintViolation`,
`not found` text → `NotFound`), so a 401 or 500 mentioning
"constraint" is still `Auth`/`Connection`. Other 4xx →
`Query`; malformed HTTP/envelope bytes → `Protocol`. HTTP
framing is strict: duplicate `Content-Length`/`Transfer-Encoding`
headers, conflicting `Transfer-Encoding` + `Content-Length` (even
an empty `Transfer-Encoding`), a final transfer coding other
than `chunked`, non-digit `Content-Length`, statuses outside
three digits in 100..=599, bare-LF line endings, and heads over
64 KiB all fail; chunked bodies must be CRLF-terminated
throughout (trailers included) and are capped at 32 MiB.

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
// meta.meta.bookmark is Option<str>; the session stores it as a D1Bookmark:
match meta.meta.bookmark {
    .Some(bookmark) => assert client.bookmark() == .Some(.Opaque(bookmark)),
    .None => assert client.bookmark() == .Some(.FirstPrimary),
}
```

`D1Bookmark` is `FirstPrimary` (`first-primary`),
`FirstUnconstrained` (`first-unconstrained`), or `Opaque(str)` for a
Cloudflare-issued bookmark. `D1Session.first_primary()`,
`.first_unconstrained()`, `.new(bookmark)`, `.from_bookmark(b)`,
`.bookmark()`, and `.advance(next)` track the current value; the
client attaches it as `x-d1-bookmark` and advances it from every
response's `meta.bookmark` (creating a session when none was set).
Bookmarks carrying whitespace, control characters, or
non-ASCII bytes are refused on the way in
(`try_opaque`/`try_from_str`/`D1Bookmark.validate` for checked
construction), and a response bookmark containing them fails
the call with `Protocol` rather than being stored.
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
They enforce the config `timeout_ms` (exact on connect, a shared
non-blocking poll budget for send/read) and dial IP literals
only. `D1HttpRequest.validate()` gives the same fail-closed
check (unsafe method/path/host/headers, reserved or duplicated
singleton headers) for hand-built requests; the wire encoder
additionally skips reserved/unsafe headers so `to_bytes()` can
never emit an injected line.

## Connection pool

A bounded, single-owner pool of `D1Client`s. Clients hold only
their config (and optional session bookmark); there is no socket
to close, so the pool bounds how many clients are checked out at
once. `D1Pool.new` validates the embedded connection config up
front. On release, a client's session bookmark is cleared by
default (`reset_session_on_release`, so one request's bookmark
can never bleed into another tenant's checkout); pass
`.with_reset_session_on_release(false)` to keep pooled sessions
alive. Releasing a foreign client (different account, database,
token, endpoint, or timeout) is a no-op — it is dropped without
touching this pool's counters or idle list:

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
a single-owner value (not shared across tasks).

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
redaction (including tokens echoed back by a server),
CRLF/header-injection rejection, path-segment validation, JSON
encoding for every variant (finite/safe-range-checked), both
envelope decoders' fail-closed cases, HTTP status-before-constraint
mapping, HTTP/1.1 framing smuggling cases (duplicate/conflicting
headers, strict chunked CRLF, size caps), HTTPS fail-closed
behavior over both `*_tcp` and `TcpForConfig`, TCP connect
timeouts, and pool validation/foreign-release/session-reset.
