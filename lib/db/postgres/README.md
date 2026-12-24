# neotales.db.postgres

PostgreSQL support for `neotales.db`: configuration and URL
parsing with password redaction, a pure-Blood PostgreSQL 3.0
wire-protocol codec, SCRAM-SHA-256 client authentication helpers,
a sans-I/O client drivable over `std.sys.Net`, a complete live
TCP client (`PgConnection`), a bounded connection pool
(`PgPool`), and the `PgDb` / `PgTxDb` layers for
`neotales.db.Db` / `neotales.db.TxDb`. Depends on
`neotales.db` and `neotales.crypto` (PBKDF2-HMAC-SHA256).

> **Scope:** the codec is sans-I/O and fully tested, including a
> fixed SCRAM vector computed independently (Python
> hashlib/hmac), and `PgConnection` is exercised end-to-end
> against PostgreSQL 17 over TCP (SCRAM-SHA-256 handshake,
> simple and extended queries, transactions, error recovery,
> aborted-transaction `COMMIT` handling, the pool, and both
> layers). There is still no TLS termination: the TLS-required
> modes (`Require`/`VerifyCa`/`VerifyFull`) fail closed with a
> `tls.io` error instead of silently downgrading to plaintext,
> and a server that offers TLS to a `Prefer` connection fails
> the same way. Blood's crypto is pre-alpha and unaudited — do
> not use this package with production secrets.

## Install

```blood
Package {
    name: "neotales.db.postgres"
    deps: [Dep { name: "neotales.db" }, Dep { name: "neotales.crypto" }]
}
```

## Configuration

```blood
let url = neotales.db.postgres.PgUrl.parse(
    "postgres://alice:s3cr3t@db.internal:5433/shop?sslmode=verify-full")?
let cfg = url.config()
cfg.describe()
// postgres://alice@db.internal:5433/shop?sslmode=verify-full (password redacted)
```

`postgres://` and `postgresql://` parse; percent-decoding
(strict UTF-8, decoded NUL/control bytes rejected) applies to
user, password, and database; bracketed IPv6 hosts work (garbage
after the closing bracket is rejected), `#fragments` are
rejected, and the database path must be a single segment. The
query honours `sslmode`, `application_name`, libpq-style
`user`/`password`/`host`/`port`/`dbname` overrides, and
`connect_timeout_ms` / `io_timeout_ms` / `statement_timeout_ms`;
unknown or duplicate query keys are rejected (a repeated
`sslmode` never silently downgrades the first), and an empty
`?host=` override is rejected. `describe()` never includes the
password, control-escapes the user/host/database, and every
parse/validation error is a generic `InvalidConfig` that never
echoes the URL. `PgConfig.for_database(...).with_password(...)
.with_ssl_mode(...)` builds configs without a URL.

`PgConfig.validate()` (run by `PgConnection.connect`, `dial`,
and `PgPool.new`) rejects empty user/host/database, ports
outside 1..=65535, timeouts outside their ranges (connect/I-O:
1..=300000 ms), and NUL/control bytes in user, host, database,
application name, or password (they would truncate or inject
into the C-string `StartupMessage`).

**Plaintext is loopback-only by default.** This package cannot
terminate TLS yet, so `Disable`/`Prefer` plaintext is confined
to numeric loopback hosts (`127.0.0.0/8`, `::1`, `localhost`)
unless you explicitly opt in with
`with_allow_insecure_plaintext(true)` — and even then,
cleartext/MD5 password challenges are only answered on loopback
or with `with_allow_weak_auth(true)`, so a man-in-the-middle
cannot downgrade SCRAM to plaintext password theft. The
insecure opt-ins are never taken from a URL. Connect and
per-operation I/O waits are bounded by `connect_timeout_ms`
(default 10000) and `io_timeout_ms` (default 30000) on the
non-blocking socket; `statement_timeout_ms` (default 0 = omit)
is sent as a server-side startup parameter when positive.

## Wire protocol (sans-I/O)

Frontend encoders (all fallible — embedded NULs, >65535
parameters/type OIDs, and lengths that would wrap the signed
Int32 wire fields fail `Query`/`InvalidConfig` instead of
truncating): `encode_startup`, `encode_password`,
`encode_query`, `encode_parse`, `encode_bind`,
`encode_describe`, `encode_execute`, `encode_extended_query`
(Parse+Bind+Describe+Execute+Sync with `$1..$N` text-format
parameters; `NULL` binds as length −1, blobs as `\x` hex
bytea), plus infallible `encode_flush`, `encode_sync`,
`encode_terminate`, `encode_cancel_request`,
`encode_ssl_request` (length 8 + SSL magic code 80877103; pair
with `parse_ssl_response(byte) -> bool`, where `S` is `true`,
`N` is `false`, and anything else fails `Connection`), and
`frame_message` (checked) for framed messages.

Backend decoding: `decode_message(buf) -> Option<(PgMessage,
consumed)>` — `.None` means "partial frame, feed more bytes".
Declared lengths over 64 MiB fail, every fixed-size field read
is bounds-checked (truncated `R`/`K`/`T`/`D` frames fail
`Query`, never trap), `ReadyForQuery` must carry exactly one
valid status byte, and `DataRow` column lengths below −1 fail.
`PgMessage` covers `Authentication`, `ParameterStatus`,
`BackendKeyData`, `RowDescription`, `DataRow`,
`CommandComplete`, `ReadyForQuery`, `ErrorResponse`/
`NoticeResponse` (with `message()`/`sqlstate()`/`field(code)`),
`EmptyQueryResponse`, `ParseComplete`, `BindComplete`,
`CloseComplete`, `PortalSuspended` (`'s'`), `NoData`,
`ParameterDescription`, `NotificationResponse`,
`NegotiateProtocolVersion`, and `Unknown`. A `DataRow`
converts via `PgMessage.to_row(fields)` using the preceding
`RowDescription` type OIDs and format codes — the column count
must match exactly, text must be strict UTF-8, bools must be
`t`/`f`, non-finite floats and non-`\x` bytea are rejected,
binary-format columns are rejected; int2/4/8, float4/8, text,
bool, and bytea decode to typed `neotales.db.Row` values.

```blood
let client = neotales.db.postgres.PgClient.new(cfg)
client.feed(inbound_bytes.clone())
match client.next_message()? {
    .Some(msg) => { /* … */ }
    .None => { /* partial frame */ }
}
```

The sans-I/O client tracks the last `ReadyForQuery`
transaction status (`transaction_status()`), clears readiness
when a pipeline starts, and poisons itself on any decode
failure (`is_poisoned()`) so a desynchronized stream is never
reused. Its buffer is a `std.bytes.Bytes` consumed per frame
(no whole-buffer clone per message).

Socket driving over `std.sys.Net` (IP-literal hosts; dialing is
bounded by the connect timeout and the socket is non-blocking
for deadline-bounded I/O): `dial(cfg)`, `write_all(fd, bytes)`,
`read_available(fd, mut client)`, `close_quiet(fd)`.

## Live connection

`PgConnection` is **linear**: it owns the socket descriptor,
operations borrow it mutably, and
`PgConnection.close(move conn)` consumes it exactly once (a
second close does not compile, so the descriptor can neither
leak nor be double-closed; `defer PgConnection.close(move conn)`
beside creation is the idiom). `PgConnection.connect(cfg)`
dials, sends the startup message (which pins
`client_encoding=UTF8` and `bytea_output=hex`), and runs the
authentication handshake to `ReadyForQuery` under a strict
state machine: `AuthenticationOk`, cleartext/MD5 challenges
(loopback or weak-auth opt-in only), and the SASL/SCRAM-SHA-256
exchange PostgreSQL 17 uses by default. Mutual authentication
is mandatory — the connection is trusted only after
`AuthenticationSASLFinal` verified the server proof and
`ReadyForQuery` arrived idle; out-of-order or unexpected
startup messages fail closed, and the retained password is
zeroized and cleared once authentication completes. Hosts must
be IP literals (`std.sys.Net` connects by address). Queries run
simple (`query`/`execute`) or extended with
`neotales.db.Value` parameters
(`query_params`/`execute_params`, `Parse`+`Bind`+`Describe`+
`Execute`+`Sync`); `execute` sums affected counts across
statements. Result rows are decoded from the `RowDescription`
type OIDs into typed `neotales.db.Row`s.

Server errors are classified by SQLSTATE into
`DbError.ConstraintViolation` (`23*`), `TypeMismatch`
(`22*`/`42804`), `NotFound` (`42*`), `Connection`
(`08*`/`28*`, `FATAL`/`PANIC` severity), or a sanitized
`Query("postgres error <code>")` — the raw server message text
(least the parameter values it can leak) never reaches a
`DbError`. The one compatibility exception is `42P01`
(undefined table): it stays a `Query` rebuilt as
`postgres error 42P01: relation "<name>" does not exist` from
the validated relation identifier only, because
`neotales.db.is_missing_table_error` recognizes a missing
migration ledger from exactly that shape. Errors surface only
after the pipeline drains to `ReadyForQuery`, so the same
connection stays usable after a SQL error; transport/framing
failures poison it (`is_poisoned()` / `is_closed()`).
`transaction_status()` exposes the last status byte, and
`cancel()` issues a PostgreSQL cancel request on a side
connection.

`begin`/`commit`/`rollback` verify the server's completion
tag and status: committing an aborted transaction fails with
`Query("postgres COMMIT rolled back an aborted transaction")`
(PostgreSQL answers `COMMIT` with a `ROLLBACK` tag) instead
of silently losing the writes.

```blood
provide { std.sys.Host } {
    let cfg = neotales.db.postgres.PgConfig
        .for_database("blood", "127.0.0.1", 5432u64, "blooddb")
        .with_password("bloodpass")
        .with_ssl_mode(neotales.db.postgres.SslMode.Disable)
    let conn = neotales.db.postgres.PgConnection.connect(cfg)?
    defer neotales.db.postgres.PgConnection.close(move conn)

    let rows = conn.query("SELECT 1 AS one, 'hello' AS greeting, true AS flag, NULL AS missing")?
    assert rows[0].clone().get_i64("one")? == 1i64

    conn.execute_params("INSERT INTO items (id, name) VALUES ($1, $2)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])?
    let found = conn.query_params("SELECT name FROM items WHERE id = $1",
        [neotales.db.Value.int(1i64)])?
    assert found[0].clone().get_str("name")? == "widget"

    conn.begin()?
    conn.execute("INSERT INTO items (id, name) VALUES (2, 'ghost')")?
    conn.rollback()?
}
```

Connecting to a just-started container may need a short retry:
the `postgres:17-alpine` entrypoint's temporary init server
listens on TCP, prints the same ready log line as the real
server, then shuts down, so the first attempt can race it (the
socket closes mid-handshake). The live test's
`connect_when_ready` helper shows the pattern.

## SSL negotiation (`SslMode`)

`PgConnection.connect(cfg)` honours `cfg.ssl_mode` before the
`StartupMessage`:

- `Disable` — connects directly in plaintext, loopback hosts
  only unless `allow_insecure_plaintext` is set.
- `Prefer` — sends an `SSLRequest` (`encode_ssl_request()`).
  A server reply of `N` proceeds cleanly in plaintext (same
  loopback/opt-in rule); a reply of `S` fails with
  `Connection("TLS upgrade requires tls.io; use SslMode.Disable for plaintext")`,
  because this package cannot complete a TLS upgrade yet.
- `Require`, `VerifyCa`, `VerifyFull` — fail closed before
  dialing with `Connection("TLS upgrade requires tls.io")`.
  They never silently downgrade to plaintext.

## Connection pool (`PgPool`)

`PgPool` is a linear, owned, bounded pool: it holds idle
`PgConnection`s in a `Vec` plus an in-use counter; it is a
single-owner value, not shared across tasks.
`PgPoolConfig.new(conn)` defaults to `max_size: 4` and
`validate_on_acquire: true`; `PgPool.new` validates the
connection config and rejects `max_size: 0` with
`InvalidConfig`.

```blood
provide { std.sys.Host } {
    let cfg = neotales.db.postgres.PgConfig
        .for_database("blood", "127.0.0.1", 5432u64, "blooddb")
        .with_password("bloodpass")
        .with_ssl_mode(neotales.db.postgres.SslMode.Prefer)
    let pool = neotales.db.postgres.PgPool.new(
        neotales.db.postgres.PgPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.db.postgres.PgPool.close_all(move pool)

    let conn = pool.acquire()?
    let queried = try conn.query("SELECT 1 AS one")
    pool.release(move conn)
    assert queried?[0].clone().get_i64("one")? == 1i64
    assert pool.idle_count() == 1u64
}
```

`acquire` pops an idle connection when one is available —
skipping closed/poisoned/in-transaction idle connections and,
when `validate_on_acquire` is set, probing with `SELECT 1` and
discarding dead connections — otherwise opens a new connection
(stamped with the pool's provenance tag) while
`in_use_count() < max_size()`, else fails with
`Connection("pool exhausted")`. `release` decrements the
in-use count only for connections this pool issued (foreign
handles are closed without touching the count), rolls back any
open transaction, runs `DISCARD ALL` to reset session state
(GUCs, temp tables, prepared statements, advisory locks), and
pools the connection only when that cleaning succeeds and it is
back at idle status; anything else is closed. `discard`
retires a checked-out connection without pooling it.
`close_all(move pool)` closes every idle connection and
consumes the pool, so nothing can be (re)pooled into a closed
pool; connections still checked out remain the caller's
responsibility — release or close them first (closing a pooled
connection directly leaks its in-use slot, a linearity
limitation).

## Layers (`PgDb` / `PgTxDb`)

```blood
provide { std.sys.Host, neotales.db.postgres.PgDb(cfg) } {
    // Parameterless statements use the simple query protocol,
    // so multi-statement scripts work; parameterized ones bind
    // $1..$N over the extended protocol.
    neotales.db.Db.execute("CREATE TABLE t (id INT); INSERT INTO t VALUES (1)", [])?
    let rows = neotales.db.Db.query("SELECT id FROM t WHERE id = $1", [neotales.db.Value.int(1i64)])?
}

provide { std.sys.Host, neotales.db.postgres.PgTxDb(cfg) } {
    let tx = neotales.db.TxDb.begin(.ReadCommitted)?
    neotales.db.TxDb.execute("INSERT INTO t VALUES ($1)", [neotales.db.Value.int(2i64)])?
    neotales.db.TxDb.commit(move tx)?
}
```

`PgDb` is the `neotales.db.Db` layer over one connection held
in a one-slot channel; the connection is closed when the
`provide` block exits, and a transport failure poisons it
(subsequent calls fail closed). `PgTxDb` is the
`neotales.db.TxDb` layer over the same shape: `begin` runs
`BEGIN ISOLATION LEVEL ...` (`Immediate` degrades to
`READ COMMITTED`) and hands out sequential ids, a second
`begin` while a transaction is active fails closed, and
`commit`/`rollback` verify the handle is the active
transaction before finishing it (including the aborted-`COMMIT`
tag check). Statements issued between `begin` and
`commit`/`rollback` run inside the transaction. Provide one
layer or the other, not both (each opens its own connection).

## SCRAM-SHA-256

```blood
let (first, state) = neotales.db.postgres.scram_client_first_random("alice")?
// … send scram_initial_response(first) in a SASLInitialResponse …
// … receive the server-first message (r=…,s=…,i=…) …
let fin = neotales.db.postgres.scram_client_final(state, "password", server_first)?
// … send fin.message in a SASLResponse …
// … verify the server-final proof before trusting the session …
let ok = neotales.db.postgres.scram_verify_server_final(mut fin, server_final)
```

Key derivation is `neotales.crypto.pbkdf2_hmac_sha256`; proofs
use `std.crypto.HmacSha256`. Nonces must be printable ASCII
excluding `,`/`=`; server messages are parsed strictly
(single-letter keys, no duplicates, no `m=` mandatory
extensions, plain-digit iteration counts capped at 1,000,000,
non-empty salts, server nonce extending the client nonce).
Derived secret buffers (salted password during derivation,
client/stored/server keys, signatures, proofs, MD5 stages) are
zeroized, `ScramClientFinal.salted_password` is private, and
`scram_verify_server_final` zeroizes it on every path. A nonce
mismatch or malformed server-first fails with `Connection`
(the server message is never echoed). Cleartext
`PasswordMessage` encoding is also provided for loopback/weak
-auth-opted-in password challenges.

## Migrations

`migration_table_sql()` returns the PostgreSQL
`_neotales_migrations` DDL. `neotales.db.MigrationRunner` runs
against `PgDb`: bookkeeping statements compile to `$1..$4`
placeholders, runner DDL scripts (parameterless) run over the
simple query protocol so multi-statement migrations apply, and
a missing ledger table surfaces as the sanitized
`42P01` `Query` error `neotales.db.is_missing_table_error`
recognizes. The live suite exercises this path end-to-end.

## Tests

```sh
blood test lib/db/postgres
```

The suite includes a live PostgreSQL 17 integration test
(`src/postgres_live_tests.blood`) gated on
`neotales.test_containers_lite.is_available()`: when Docker is
present it starts `postgres:17-alpine` on an ephemeral loopback
port and, over one SCRAM-SHA-256 connection, runs a simple
`SELECT`, creates a table, round-trips every column type through
parameterized INSERT/SELECT (including `BYTEA` bytes and
`NULL`), verifies `BEGIN`/`ROLLBACK` and `BEGIN`/`COMMIT`
visibility, proves an aborted transaction's `COMMIT` fails
loudly (and the ghost write is gone), and proves SQL-error
recovery on the same connection. A second live test covers
`PgDb` (multi-statement parameterless scripts, parameterized
queries, the sanitized missing-table error) and `PgTxDb`
(committed/aborted transactions, overlapping-`begin`
rejection, rollback). The live suite also covers
`SslMode.Prefer` against the plaintext container (the server
replies `N` to the `SSLRequest` and the SCRAM handshake
proceeds) and `PgPool` end-to-end (acquire/release with
idle/in-use counts, reuse of the released connection by backend
pid, `pool exhausted` at `max_size: 2`, and `close_all`). Unit
tests pin the encoders' NUL/oversize rejection, decoder bounds
checks and message tags, row-conversion strictness, SCRAM
strict parsing and the fixed vector, SQLSTATE error mapping
(redaction + `42P01` compatibility), URL/config hardening
(loopback plaintext, duplicate/unknown query keys, timeouts),
client poisoning/transaction-status tracking, and pool config
validation. Off Docker the live tests skip cleanly. The package
declares `test_deps: [Dep { name: "neotales.test_containers_lite" }]`
for exactly this.
