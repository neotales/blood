# neotales.db.mysql

The `neotales.db` adapter for MySQL: a thin conversion layer
and the `MysqlDb` service layer over the standalone
[`neotales.mysql`](../../mysql/README.md) client. All protocol,
auth, pooling, and TLS details live in that package; this one
maps its types onto the unified `neotales.db` surface
(`Value`, `Row`, `QueryResult`, `DbError`, the `Db` service,
the fluent query builders, and `MigrationRunner`).

> **Scope and limitations — read before use:**
>
> - **No TLS in the core client.** This adapter inherits
>   `neotales.mysql`'s limits: `SslMode.Require` / `VerifyCa` /
>   `VerifyFull` fail closed before dialing, and `Prefer`
>   proceeds in plaintext (it behaves exactly like `Disable`
>   today). See [`lib/mysql/README.md`](../../mysql/README.md)
>   for the full list, including the loopback restriction on
>   the plaintext RSA full-auth exchange.
> - **Hosts must be IP literals.** `std.sys.Net` connects by
>   address, so there is no DNS resolution: a hostname such as
>   `db.internal` fails at connect time with a `Connection`
>   error. Resolve names yourself and pass the IP (for example
>   `127.0.0.1`); `config_from_url` accepts hostnames
>   syntactically, but they will not dial.
> - **One connection, no transaction layer.** `MysqlDb` holds a
>   single `MysqlConnection` (no pool, no `TxDb`): statements
>   are serialized on it, each runs in autocommit (enforced at
>   connect, below), and a raw `BEGIN` left open at statement
>   end discards the connection (rolling the transaction
>   back) rather than spanning statements. For pooled or
>   transactional access use the standalone
>   `neotales.mysql.MysqlPool` / `MysqlConnection` directly.
> - **Pre-alpha, unaudited crypto** in the core client — do
>   not use with production secrets.

## Install

```blood
Package {
    name: "neotales.db.mysql"
    deps: [Dep { name: "neotales.db" }, Dep { name: "neotales.mysql" }]
}
```

## The `MysqlDb` layer

```blood
let cfg = neotales.db.mysql.config_from_url(
    "mysql://alice:s3cr3t@127.0.0.1:3306/shop?ssl_mode=prefer")?
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    assert neotales.db.dialect() == .Mysql
    let _ = neotales.db.execute(
        "CREATE TABLE users (id BIGINT PRIMARY KEY, email VARCHAR(255) NOT NULL)", [])?
    let inserted = neotales.db.execute(
        "INSERT INTO users (id, email) VALUES (?, ?)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("alice@example.com")],
    )?
    assert inserted.rows_affected == 1u64
    assert inserted.rows.is_empty()
    let found = neotales.db.query(
        "SELECT email FROM users WHERE id = ?",
        [neotales.db.Value.int(1i64)],
    )?
    assert found.rows[0u64].clone().get_str("email")? == "alice@example.com"
}
```

`MysqlDb(config)` opens one `neotales.mysql.MysqlConnection`
and checks it out of a one-slot channel per statement (the same
pattern as `SqliteDb`). It reports `Dialect.Mysql` (`?`
placeholders, backtick quoting), so everything compiled for
`.Mysql` runs against it directly. The connection is closed
when the `provide` block exits.

Two behaviours matter:

- **Session verification on connect.** Before the layer opens,
  the connection runs `SET SESSION autocommit = 1` and reads
  back `@@SESSION.autocommit`, the three session charsets, and
  `@@SESSION.sql_mode`. The layer fails closed
  (`DbError.UnsupportedDialect`, socket closed) unless
  autocommit is on, all charsets are `utf8mb4`, and `sql_mode`
  contains neither `NO_BACKSLASH_ESCAPES` nor `ANSI_QUOTES`
  (see `session_hygiene_ok`). This prevents a server configured
  with `autocommit = 0` from silently deferring every write,
  and keeps literal escaping assumptions honest.
- **Poisoned connections are discarded, not reused.** A
  statement that fails with a server `ERR` reply (syntax
  error, constraint violation, ...) leaves the wire stream
  synchronized, so the layer stays usable. A statement that
  leaves the connection poisoned — a transport/framing/
  mid-stream decode failure (`is_broken()`), a closed socket,
  or a still-open transaction (`in_transaction()`, e.g. a raw
  `BEGIN` with no `COMMIT`) — closes that connection instead
  of returning it to the channel (closing also rolls any open
  transaction back server-side), so stale bytes can never leak
  into an unrelated statement. Every later statement on the
  layer then fails fast with `DbError.Connection`; exit the
  `provide` block and open a fresh layer to reconnect (there
  is no transparent reconnect).

`Db.execute` follows the shared contract: produced rows are
discarded and only `rows_affected` is returned
(`QueryResult.affected`); use `Db.query` to keep rows.

## Fluent query builders and migrations

```blood
let insert = neotales.db.insert_into(.Mysql, "items", ["id", "name", "active", "score", "payload", "note"])
    .row([
        neotales.db.Value.int(1i64),
        neotales.db.Value.text("widget"),
        neotales.db.Value.bool(true),
        neotales.db.Value.float(2.5),
        neotales.db.Value.blob([222u8, 173u8, 190u8, 239u8]),
        neotales.db.Value.Null,
    ])
    .build()?
let _ = neotales.db.execute_compiled(insert)?

let select = neotales.db.select(.Mysql, "items")
    .columns(["id", "name"])
    .where_eq("id", neotales.db.Value.int(1i64))
    .build()?
let found = neotales.db.query_compiled(select)?

let update = neotales.db.update(.Mysql, "items")
    .set("name", neotales.db.Value.text("gadget"))
    .where_eq("id", neotales.db.Value.int(1i64))
    .build()?
let _ = neotales.db.execute_compiled(update)?

let delete = neotales.db.delete_from(.Mysql, "items")
    .where_eq("id", neotales.db.Value.int(1i64))
    .build()?
let _ = neotales.db.execute_compiled(delete)?
```

The same builders are also available as dialect-bound helpers
in this package: `select_builder(table)`,
`insert_builder(table, columns)`, `update_builder(table)`,
and `delete_builder(table)`.

Migrations work unchanged, with the MySQL bookkeeping table
(`ENGINE=InnoDB`):

```blood
let runner = neotales.db.mysql.migration_runner()
// identical to neotales.db.MigrationRunner.new(.Mysql)
let applied_now = runner.apply_all([m1, m2])?
let again = runner.apply_all([m1, m2])?   // 0: idempotent
let statuses = runner.status([m1, m2])?   // both .Applied
```

Helpers in this package: `dialect()` (`.Mysql`),
`migration_runner()`, `migration_table_sql()`, the builder
helpers above, `is_auth_server_error(code, sql_state)`,
`session_hygiene_ok(values)` (with the `SessionValues`
struct), and `config_from_url(url)` (parses a `mysql://` URL
into a core `MysqlConfig`, validates it, and maps failures to
`DbError` without ever echoing the URL — a user-less URL
fails here with `DbError.InvalidConfig` rather than at
connect time).

## Conversions

`src/adapter.blood` converts in both directions:
`to_mysql_value` / `from_mysql_value`, `to_mysql_params`,
`from_mysql_row` / `from_mysql_rows`, `from_mysql_result`, and
`from_mysql_error`, plus owned-value `into_*` twins
(`into_mysql_value`, `into_db_value`, `into_mysql_params`,
`into_db_row`, `into_db_rows`, `into_db_result`) that consume
their inputs and move `Text`/`Blob` payloads with no copy.
The `MysqlDb` layer uses the `into_*` forms on its hot path,
so result rows are never deep-cloned by this adapter.
Two behaviours to know:

- **Booleans.** MySQL has no native boolean: sending
  `Value.Bool` works (it travels as an 8-byte integer), but a
  `BOOLEAN`/`TINYINT(1)` column reads back as `Value.Int(1)` /
  `Value.Int(0)`, so `Row.get_bool` will not accept it — use
  `get_i64` for such columns (or the standalone client's
  `MysqlRow.get_bool`, which accepts both). The core
  `last_insert_id` has no `neotales.db` counterpart and is
  dropped by `from_mysql_result`.
- **Errors.** `InvalidConfig` → `DbError.InvalidConfig`;
  `Connection`/`Auth` → `DbError.Connection`;
  `Protocol` → `DbError.Query` (in the core client this
  variant covers deterministic faults such as parameter-count
  mismatch, non-finite float parameters, and decode errors —
  caller bugs, not transient network failures — as well as
  genuine wire faults, which additionally discard the layer
  connection as described above); `TypeMismatch` →
  `DbError.TypeMismatch`; `ColumnNotFound` →
  `DbError.NotFound` (message `"column <name>"`); a server
  constraint violation (see `MysqlError.is_constraint_violation`)
  → `DbError.ConstraintViolation`; a server auth/access error
  (`1045` access denied, `1044` database access denied,
  `1049` unknown database, or SQLSTATE `28000`) →
  `DbError.Connection`; any other server error →
  `DbError.Query`. Server-error messages are reduced to
  `"mysql error <code>"` because the server's own text can
  embed parameter values — this includes `"mysql error 1146"`
  for `ER_NO_SUCH_TABLE`, preserved verbatim because the
  migration runner's missing-table detection matches on it.
  Use the standalone client for the full text.

## Tests

`blood test lib/db/mysql` runs conversion/dialect/migration/
error-mapping/session-hygiene unit tests
(`src/db_mysql_tests.blood`) plus a live `mysql:8.4`
integration test (`src/db_mysql_live_tests.blood`, gated on
Docker availability — without Docker it passes vacuously,
like the other live tests in this repo, so a green run on a
Docker-less machine covers only the unit tests) exercising
the layer end to end: dialect, migrations (apply +
idempotency + status), and CRUD with every `neotales.db.Value`
type through the fluent builders. As in the core package's
live tests, the container request is built locally with a
TCP readiness wait plus a connect-retry loop: the harness's
log wait merges stdout and stderr
(`combined_log_text` in `lib/test_containers_lite`), but the
image's temporary init server prints the same
`ready for connections` line as the real server, so a bare
log wait can fire against the init server — `wait_tcp` on
3306 plus whole-connect retries absorb that race. See the
comment on `mysql_container_request` in the test file and
`lib/mysql/README.md`.
