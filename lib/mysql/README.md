# neotales.mysql

A standalone, pure-Blood MySQL 8+ client: configuration and URL
parsing with password redaction, a sans-I/O wire-protocol codec
(text and binary protocols), the `mysql_native_password` and
`caching_sha2_password` handshakes (including the RSA full-auth
exchange over plaintext TCP), a live TCP client
(`MysqlConnection`), and a bounded connection pool
(`MysqlPool`). It depends only on `neotales.crypto`
(`BigUint` for RSA) — **not** on `neotales.db`. For the
`neotales.db` service-layer adapter, see
[`lib/db/mysql/README.md`](../db/mysql/README.md)
(`neotales.db.mysql`).

> **Scope and limitations — read before use:**
>
> - **No TLS.** There is no TLS termination yet (`tls.io`).
>   `SslMode.Require` / `VerifyCa` / `VerifyFull` fail closed
>   before dialing with `"TLS upgrade requires tls.io"` — they
>   never silently downgrade. `Disable` and `Prefer` proceed in
>   plaintext (`Prefer` therefore behaves exactly like
>   `Disable` today). Note the plaintext `caching_sha2_password`
>   full-auth path still never sends the cleartext password:
>   it RSA-encrypts it (RSAES-OAEP-SHA1) with the server's
>   public key, and `mysql_clear_password` fails closed. But
>   the server seed and PEM travel unauthenticated, so that
>   exchange only runs to a numeric loopback host
>   (`127.0.0.0/8` or `::1`) unless you explicitly opt in with
>   `MysqlConfig.with_allow_plaintext_rsa(true)`; otherwise a
>   MITM could substitute its own RSA key and recover the
>   password. The fast-auth scramble path is unaffected.
> - **Hosts must be IP literals.** `std.sys.Net` connects by
>   address, so `MysqlConnection.connect` does no DNS resolution
>   (a name fails with a generic `Connection` error). Resolve
>   names yourself and pass the IP.
> - **Types are the closed `MysqlValue` set** (`Null`, `Bool`,
>   `Int`, `Float`, `Text`, `Blob`): no implicit coercion in the
>   typed row getters. MySQL `BOOLEAN` is `TINYINT(1)` and
>   reads back as `Int(1)`/`Int(0)` (`MysqlRow.get_bool` accepts
>   both `Bool` and `Int(0)`/`Int(1)`); `DECIMAL` and temporal
>   columns read as `Text`; `ENUM`/`SET` and JSON read as
>   `Text` (a `VARCHAR ... COLLATE utf8mb4_bin` column is text
>   too -- only the binary pseudo-charset 63 reads as `Blob`);
>   `BIT` reads as `Int`. An unsigned integer (or `BIT(64)`)
>   above `i64` range fails instead of wrapping. The
>   `collation` config field is stored and validated but not
>   yet sent on the wire (only the numeric charset id is).
> - One statement per `query`/`execute` call (the text protocol
>   path collects multi-result responses, but the client does
>   not enable multi-statements). The default charset is
>   utf8mb4 (id 45).
>   Connect/read/write timeouts are bounded
>   (`connect_timeout_ms` 15000, `read_timeout_ms` /
>   `write_timeout_ms` 30000 per packet by default).
> - Blood's crypto is pre-alpha and unaudited — do not use this
>   package with production secrets.

## Install

```blood
Package {
    name: "neotales.mysql"
    deps: [Dep { name: "neotales.crypto" }]
}
```

## Configuration

```blood
let url = neotales.mysql.MysqlUrl.parse(
    "mysql://alice:s3cr3t@db.internal:3307/shop?ssl_mode=prefer")?
let cfg = url.config()
cfg.describe()
// mysql://alice@db.internal:3307/shop?ssl_mode=prefer (password redacted)
```

`mysql://user:pass@host:3306/db` parses with percent-decoding
of user, password, database, query keys, and query values;
both `ssl_mode` and `ssl-mode` are honoured, as are `charset`,
`collation`, `connect_timeout_ms`, `read_timeout_ms`,
`write_timeout_ms`, and `allow_plaintext_rsa`; the default
port is 3306, and bracketed IPv6 hosts work. Malformed input
fails closed: a `#fragment`, a garbage IPv6 tail, `charset=0`,
a zero timeout, invalid UTF-8 from percent-decoding, and any
unknown query key (a misspelled `sslmod` must never silently
leave you at the plaintext default) are all `InvalidConfig`.
`describe()` never includes the password, and every parse or
validation error is a generic `InvalidConfig` that never echoes
the URL. `MysqlConfig.for_database(user, host, port, database)
.with_password(...).with_ssl_mode(...)` builds configs without
a URL; `validate()` requires a non-empty user and host, a
port in 1..=65535, no embedded NUL bytes in
host/user/database/password/collation, host/user at most 255
bytes, database at most 64 bytes, a non-zero charset, and
positive timeouts (the database may be empty).

## Quick start

```blood
provide { std.sys.Host } {
    let cfg = neotales.mysql.MysqlConfig
        .for_database("blood", "127.0.0.1", 3306u64, "blooddb")
        .with_password("bloodpass")
    let conn = neotales.mysql.MysqlConnection.connect(cfg)?
    conn.ping()?
    let _ = conn.execute("CREATE TABLE items (id INT PRIMARY KEY, name VARCHAR(255))")?
    let inserted = conn.execute_params(
        "INSERT INTO items (id, name) VALUES (?, ?)",
        [neotales.mysql.MysqlValue.int(1i64), neotales.mysql.MysqlValue.text("widget")],
    )?
    assert inserted.rows_affected == 1u64
    let result = conn.query_params(
        "SELECT id, name FROM items WHERE id = ?",
        [neotales.mysql.MysqlValue.int(1i64)],
    )?
    assert result.rows[0u64].clone().get_str("name")? == "widget"
    conn.begin()?
    let _ = conn.execute_params("UPDATE items SET name = ? WHERE id = ?", [
        neotales.mysql.MysqlValue.text("gadget"),
        neotales.mysql.MysqlValue.int(1i64),
    ])?
    conn.commit()?
    conn.close()
}
```

Statements without parameters run over the text protocol
(`COM_QUERY`, which also covers DDL and transaction control);
statements with parameters — including an empty list routed to
`COM_QUERY` — run prepared (`COM_STMT_PREPARE` →
`COM_STMT_EXECUTE` → `COM_STMT_CLOSE`, always closing the
statement, even on error). `query` and `execute` both return a
`MysqlResult` (`rows`, `rows_affected`, `last_insert_id`).

## Values, rows, and errors

`MysqlValue` constructors: `.null()`, `.bool(b)`, `.int(n)`,
`.float(f)`, `.text(s)`, `.blob(bytes)`. `MysqlRow` getters
(`get_i64`, `get_f64`, `get_str`, `get_bool`, `get_blob`,
`is_null`, `column_index`) fail with `MysqlError`:
`ColumnNotFound { name }` for an absent column and
`TypeMismatch { message }` for the wrong variant (including
`NULL`).

`MysqlError` variants: `InvalidConfig`, `Connection`, `Auth`,
`Protocol` (all `{ message }`), `Server { code, sql_state,
message }`, `TypeMismatch { message }`, and
`ColumnNotFound { name }`, with `message()`, `describe()`,
`kind()`, and `is_constraint_violation()` (duplicate key 1062,
foreign-key 1451/1452/1216/1217, NOT NULL 1048, check
constraints 3819/4025, and any SQLSTATE in the `23xxx`
integrity class).
This package's own error messages never contain the password;
`Server.message` is the server's text verbatim and can mention
parameter values (e.g. a duplicate key).

## Connection pool

```blood
let pool = neotales.mysql.MysqlPool.new(
    neotales.mysql.MysqlPoolConfig.new(cfg).with_max_size(2u64))?
let conn = pool.acquire()?
let _ = conn.query("SELECT 1")?
pool.release(move conn)
// A later acquire() reuses the same connection_id() after a
// COM_PING validation probe (validate_on_acquire, default on).
pool.close_all()
```

Defaults: `max_size` 4, `validate_on_acquire` true. At
capacity, `acquire` fails with `Connection("pool exhausted")`
instead of blocking; dead idle connections are transparently
discarded and replaced. `release` never pools a poisoned
connection (a transport/framing/decode error sets its
`is_broken()` flag) or one still inside a transaction
(`in_transaction()`), and healthy connections are returned
through `COM_RESET_CONNECTION` so session state cannot leak
to the next borrower. The pool config retains the dial
password (it must, to open new connections); connections
themselves zeroize it out of their retained state after the
handshake, so `MysqlConnection.config()` returns a
password-free config. Never `.clone()` a `MysqlConnection`:
it holds a raw descriptor integer, so a clone aliases the
same socket (move it; `close` exactly once). The pool is a
single-owner value (not shared across tasks).

## Wire protocol (sans-I/O)

`src/wire.blood` is a complete MySQL 8+ codec, usable without
sockets: packet framing (3-byte little-endian length + 1-byte
sequence, multi-packet splitting/reassembly at `0xFFFFFF`),
length-encoded ints/strings, `HandshakeV10` parsing and
`HandshakeResponse41` encoding, `OK`/`ERR`/`EOF`/
`AuthSwitchRequest`/`AuthMoreData` decoding, column-definition
parsing, text- and binary-protocol resultset decoding, and the
`COM_QUERY` / `COM_PING` / `COM_QUIT` / `COM_STMT_PREPARE` /
`COM_STMT_EXECUTE` / `COM_STMT_CLOSE` /
`COM_RESET_CONNECTION` encoders (binary
parameter encoding covers NULL bitmap and the MySQL types for
`Null`/`Bool`/`Int`/`Float`/`Text`/`Blob`). `src/auth.blood`
holds the scrambles and `encrypt_caching_sha2_rsa` (PEM →
SPKI DER → RSAES-OAEP-SHA1 via `neotales.crypto.BigUint.mod_pow`
and `std.sys.Random`). Handshake-phase packets are capped
at `MAX_HANDSHAKE_PACKET_BYTES` (64 KiB), result columns at
`MAX_RESULT_COLUMNS` (4096) with metadata capped at
`MAX_METADATA_BYTES` (1 MiB), rows at `MAX_RESULT_ROWS`
(1,000,000), and the auth exchange at `MAX_AUTH_ROUNDS` (8,
with at most one RSA full-auth).

## Tests

`blood test lib/mysql` runs the protocol/unit tests
(`src/mysql_tests.blood`) plus live tests against a real
`mysql:8.4` container (`src/mysql_live_tests.blood`, gated on Docker
availability; like the other live tests in this repo they
skip vacuously when Docker is unavailable): `caching_sha2_password`
fast and full auth, CRUD over every value type plus
`DECIMAL`, temporal, `ENUM`/`SET`, `BIT`, unsigned `BIGINT`,
`VARBINARY`, `utf8mb4_bin` collation and `JSON` columns over
both protocols, transactions, and the pool. One harness
note: the live tests build their container request locally
(same image/env/publish as
`neotales.test_containers_lite.mysql_request`, with a tmpfs
datadir, faster boot flags, and `wait_tcp` instead of a log
wait because the temporary init server also prints the ready
line) — see the comment on `mysql_container_request` in the
test file.
