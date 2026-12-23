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
>   public key, and `mysql_clear_password` fails closed.
> - **Hosts must be IP literals.** `std.sys.Net` connects by
>   address, so `MysqlConnection.connect` does no DNS resolution
>   (a name fails with a generic `Connection` error). Resolve
>   names yourself and pass the IP.
> - **Types are the closed `MysqlValue` set** (`Null`, `Bool`,
>   `Int`, `Float`, `Text`, `Blob`): no implicit coercion in the
>   typed row getters. MySQL `BOOLEAN` is `TINYINT(1)` and
>   reads back as `Int(1)`/`Int(0)` (`MysqlRow.get_bool` accepts
>   both `Bool` and `Int(0)`/`Int(1)`); `DECIMAL` and temporal
>   columns read as `Text`; `BIT` reads as `Int`; a binary-
>   charset column reads as `Blob`. An unsigned integer above
>   `i64` range fails instead of wrapping.
> - One statement per `query`/`execute` call (the text protocol
>   path collects multi-result responses, but the client does
>   not enable multi-statements). The default charset is
>   utf8mb4 (id 45).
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
of user, password, database, and query values; both `ssl_mode`
and `ssl-mode` are honoured, as are `charset` and `collation`;
the default port is 3306, and bracketed IPv6 hosts work.
`describe()` never includes the password, and every parse or
validation error is a generic `InvalidConfig` that never echoes
the URL. `MysqlConfig.for_database(user, host, port, database)
.with_password(...).with_ssl_mode(...)` builds configs without
a URL; `validate()` requires a non-empty user and host and a
port in 1..=65535 (the database may be empty).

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
constraints 3819/4025, and the whole `23000` SQLSTATE class).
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
discarded and replaced. The pool is a single-owner value (not
shared across tasks).

## Wire protocol (sans-I/O)

`src/wire.blood` is a complete MySQL 8+ codec, usable without
sockets: packet framing (3-byte little-endian length + 1-byte
sequence, multi-packet splitting/reassembly at `0xFFFFFF`),
length-encoded ints/strings, `HandshakeV10` parsing and
`HandshakeResponse41` encoding, `OK`/`ERR`/`EOF`/
`AuthSwitchRequest`/`AuthMoreData` decoding, column-definition
parsing, text- and binary-protocol resultset decoding, and the
`COM_QUERY` / `COM_PING` / `COM_QUIT` / `COM_STMT_PREPARE` /
`COM_STMT_EXECUTE` / `COM_STMT_CLOSE` encoders (binary
parameter encoding covers NULL bitmap and the MySQL types for
`Null`/`Bool`/`Int`/`Float`/`Text`/`Blob`). `src/auth.blood`
holds the scrambles and `encrypt_caching_sha2_rsa` (PEM →
SPKI DER → RSAES-OAEP-SHA1 via `neotales.crypto.BigUint.mod_pow`
and `std.sys.Random`).

## Tests

`blood test lib/mysql` runs the protocol/unit tests
(`src/mysql_tests.blood`) plus live tests against a real
`mysql:8.4` container (`src/mysql_live_tests.blood`, gated on
Docker availability): `caching_sha2_password` fast and full
auth, CRUD over every value type, transactions, and the pool.
One harness note: the live tests build their container request
locally (same image/env/publish as
`neotales.test_containers_lite.mysql_request`, but `wait_tcp`
instead of a log wait) because mysqld writes its ready line to
stderr while the harness's log wait reads container stdout —
see the comment on `mysql_container_request` in the test file.
