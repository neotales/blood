# neotales.db.postgres

PostgreSQL support for `neotales.db`: configuration and URL
parsing with password redaction, a pure-Blood PostgreSQL 3.0
wire-protocol codec, SCRAM-SHA-256 client authentication helpers,
and a sans-I/O client drivable over `std.sys.Net`. Depends on
`neotales.db` and `neotales.crypto` (PBKDF2-HMAC-SHA256).

> **Scope:** the codec is sans-I/O and fully tested, including a
> fixed SCRAM vector computed independently (Python
> hashlib/hmac). There is no connection pool and no TLS
> termination yet: `SslMode` is carried in configuration so
> deployments pin their requirement (`Require`/`VerifyFull`)
> explicitly, but the socket helpers speak plaintext. Blood's
> crypto is pre-alpha and unaudited — do not use this package
> with production secrets. Live-server integration tests are
> future work.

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
