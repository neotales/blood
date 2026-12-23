# neotales.db.postgres

PostgreSQL support for `neotales.db`: configuration and URL
parsing with password redaction, a pure-Blood PostgreSQL 3.0
wire-protocol codec, SCRAM-SHA-256 client authentication helpers,
a sans-I/O client drivable over `std.sys.Net`, and a complete
live TCP client (`PgConnection`) verified against a real
`postgres:17-alpine` container. Depends on `neotales.db` and
`neotales.crypto` (PBKDF2-HMAC-SHA256).

> **Scope:** the codec is sans-I/O and fully tested, including a
> fixed SCRAM vector computed independently (Python
> hashlib/hmac), and `PgConnection` is exercised end-to-end
> against PostgreSQL 17 over TCP (SCRAM-SHA-256 handshake,
> simple and extended queries, transactions, error recovery).
> There is no connection pool and no TLS termination yet:
> `SslMode` is carried in configuration so deployments pin their
> requirement (`Require`/`VerifyFull`) explicitly, but the
> socket helpers speak plaintext. Blood's crypto is pre-alpha
> and unaudited — do not use this package with production
> secrets.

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

`postgres://` and `postgresql://` parse; percent-decoding applies
to user, password, and database; bracketed IPv6 hosts work; the
query honours `sslmode`, `application_name`, and libpq-style
`user`/`password`/`host`/`port`/`dbname` overrides. `describe()`
never includes the password, and every parse/validation error is
a generic `InvalidConfig` that never echoes the URL.
`PgConfig.for_database(...).with_password(...).with_ssl_mode(...)`
builds configs without a URL.

## Wire protocol (sans-I/O)

Frontend encoders: `encode_startup`, `encode_password`,
`encode_query`, `encode_parse`, `encode_bind`,
`encode_describe`, `encode_execute`, `encode_sync`,
`encode_flush`, `encode_terminate`, `encode_cancel_request`,
and `encode_extended_query` (Parse+Bind+Describe+Execute+Sync
with `$1..$N` text-format parameters; `NULL` binds as length
−1, blobs as `\x` hex bytea).

Backend decoding: `decode_message(buf) -> Option<(PgMessage,
consumed)>` — `.None` means "partial frame, feed more bytes".
`PgMessage` covers `Authentication`, `ParameterStatus`,
`BackendKeyData`, `RowDescription`, `DataRow`,
`CommandComplete`, `ReadyForQuery`, `ErrorResponse`/
`NoticeResponse` (with `message()`/`sqlstate()`/`field(code)`),
`EmptyQueryResponse`, `ParseComplete`, `BindComplete`,
`CloseComplete`, `PortalSuspended`, and `Unknown`. A `DataRow`
converts via `PgMessage.to_row(fields)` using the preceding
`RowDescription` type OIDs (text, int2/4/8, float4/8, bool,
bytea; everything else stays text).

```blood
let client = neotales.db.postgres.PgClient.new(cfg)
client.feed(inbound_bytes.clone())
match client.next_message()? {
    .Some(msg) => { /* … */ }
    .None => { /* partial frame */ }
}
```

Socket driving over `std.sys.Net` (IP-literal hosts):
`dial(cfg)`, `write_all(fd, bytes)`, `read_available(fd, mut
client)`, `close_quiet(fd)`.

## Live connection

`PgConnection.connect(cfg)` dials, sends the startup message,
and runs the full authentication handshake — `AuthenticationOk`,
cleartext and MD5 password challenges, and the SASL/SCRAM-SHA-256
exchange PostgreSQL 17 uses by default, including verifying the
server-final proof — then drains `ParameterStatus`/
`BackendKeyData` to `ReadyForQuery`. Queries run simple
(`query`/`execute`) or extended with `neotales.db.Value`
parameters (`query_params`/`execute_params`, `Parse`+`Bind`+
`Describe`+`Execute`+`Sync`); result rows are decoded from the
`RowDescription` type OIDs into typed `neotales.db.Row`s
(`Null`/`Bool`/`Int`/`Float`/`Text`/`Blob`, including `BYTEA`).
A server `ErrorResponse` surfaces as `DbError.Query` only after
the pipeline drains to `ReadyForQuery`, so the same connection
stays usable after a SQL error. `close()` sends `Terminate`,
closes the socket, and is idempotent.

```blood
provide { std.sys.Host } {
    let cfg = neotales.db.postgres.PgConfig
        .for_database("blood", "127.0.0.1", 5432u64, "blooddb")
        .with_password("bloodpass")
        .with_ssl_mode(neotales.db.postgres.SslMode.Disable)
    let conn = neotales.db.postgres.PgConnection.connect(cfg)?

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

    let tag = try {
        conn.query("SELECT * FROM nonexistent_table")?
        "ran"
    } catch {
        neotales.db.DbError.Query { .. } => "query",
        _ => ?,
    }
    assert tag == "query"
    assert conn.query("SELECT 42 AS answer")?[0].clone().get_i64("answer")? == 42i64
    conn.close()
}
```

Connecting to a just-started container may need a short retry:
the `postgres:17-alpine` entrypoint's temporary init server
listens on TCP, prints the same ready log line as the real
server, then shuts down, so the first attempt can race it (the
socket closes mid-handshake). The live test's
`connect_when_ready` helper shows the pattern.

## SCRAM-SHA-256

```blood
let (first, state) = neotales.db.postgres.scram_client_first_random("alice")?
// … send scram_initial_response(first) in a SASLInitialResponse …
// … receive the server-first message (r=…,s=…,i=…) …
let fin = neotales.db.postgres.scram_client_final(state, "password", server_first)?
// … send fin.message in a SASLResponse …
// … verify the server-final proof before trusting the session …
let ok = neotales.db.postgres.scram_verify_server_final(fin, server_final)
```

Key derivation is `neotales.crypto.pbkdf2_hmac_sha256`; proofs
use `std.crypto.HmacSha256`. A nonce mismatch or malformed
server-first fails with `Connection` (the server message is
never echoed). Cleartext `PasswordMessage` encoding is also
provided for `password` authentication challenges.

## Migrations

`migration_table_sql()` returns the PostgreSQL
`_neotales_migrations` DDL. `neotales.db.MigrationRunner` runs
unchanged: bookkeeping statements compile to `$1..$4`
placeholders, and the runner is exercised against a mock `Db`
in the tests.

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
visibility, and proves SQL-error recovery on the same
connection. Off Docker it skips cleanly. The package declares
`test_deps: [Dep { name: "neotales.test_containers_lite" }]` for
exactly this.
