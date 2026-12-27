# neotales.mysql recipes

Back to the [README](../README.md). See also the [reference](reference.md). For the shared `neotales.db` service, see `neotales.db.mysql`.

## Configure the connection

`MysqlConfig.new()` defaults to `localhost:3306`, `ssl_mode=prefer`, and charset utf8mb4 (`CHARSET_UTF8MB4`). `MysqlConfig.for_database(user, host, port, database)` fills the addressing fields. Hosts must be IP literals: `std.sys.Net` connects by address.

```blood
let cfg = neotales.mysql.MysqlConfig
    .for_database("alice", "127.0.0.1", 3306u64, "shop")
    .with_password("secret")
    .with_ssl_mode(neotales.mysql.SslMode.Disable)
    .with_charset(neotales.mysql.CHARSET_UTF8MB4)
    .with_connect_timeout_ms(5000u64)
    .with_read_timeout_ms(30000u64)
    .with_write_timeout_ms(30000u64)
cfg.validate()?
let shown = cfg.describe()
```

Or parse a URL. Both `ssl_mode`, `ssl-mode`, and `sslmode` keys are honoured, as are `charset`, `collation`, `connect_timeout_ms`, `read_timeout_ms`, `write_timeout_ms`, and `allow_plaintext_rsa`; an unknown key (a misspelled `sslmod`, for example) fails closed with `InvalidConfig` instead of silently keeping the plaintext default. `describe()` omits the password.

## Connect and run statements

```blood
provide { std.sys.Host } {
    var conn = neotales.mysql.MysqlConnection.connect(cfg)?
    defer conn.close()

    assert conn.server_version() != ""
    assert conn.connection_id() != 0u32
    conn.ping()?

    conn.execute("CREATE TABLE IF NOT EXISTS users (id INT PRIMARY KEY, email TEXT)")?
    let written = conn.execute_params(
        "INSERT INTO users (id, email) VALUES (?, ?)",
        [neotales.mysql.MysqlValue.int(1i64), neotales.mysql.MysqlValue.text("alice@example.com")],
    )?
    assert written.rows_affected == 1u64

    let found = conn.query_params("SELECT email FROM users WHERE id = ?", [
        neotales.mysql.MysqlValue.int(1i64),
    ])?
    assert found.rows[0u64].clone().get_str("email")? == "alice@example.com"

    let plain = conn.query("SELECT 1 AS one")?
    assert plain.rows[0u64].clone().get_i64("one")? == 1i64
}
```

Ownership warning: `MysqlConnection` holds a raw OS descriptor and is not linear, so `.clone()` compiles and duplicates the descriptor (closing both copies double-closes). Never clone a connection: move it, including through the pool and channel APIs, and call `close` exactly once. As a second line of defence `close` resets the descriptor to -1, and every socket path refuses a closed or broken connection.

`execute` and `execute_params` return a `MysqlResult` with `rows_affected` and `last_insert_id`; a server `ERR` packet surfaces as `MysqlError.Query` (or `Auth` for authentication failures) and leaves the connection usable.

## Drive transactions and reset the session

```blood
provide { std.sys.Host } {
    var conn = neotales.mysql.MysqlConnection.connect(cfg)?
    defer conn.close()

    conn.begin()?
    conn.execute_params("INSERT INTO users (id, email) VALUES (?, ?)", [
        neotales.mysql.MysqlValue.int(2i64),
        neotales.mysql.MysqlValue.text("ghost@example.com"),
    ])?
    conn.rollback()?

    conn.begin()?
    conn.execute_params("INSERT INTO users (id, email) VALUES (?, ?)", [
        neotales.mysql.MysqlValue.int(3i64),
        neotales.mysql.MysqlValue.text("bob@example.com"),
    ])?
    conn.commit()?

    conn.reset_connection()?
    assert !conn.in_transaction()
}
```

`reset_connection()` sends `COM_RESET_CONNECTION`, clearing session variables, temporary tables, `autocommit`, and advisory locks, and rolling back any open transaction. `is_broken()` reports a poisoned stream and `is_closed()` a closed socket; pools discard both.

## Pool connections

```blood
provide { std.sys.Host } {
    let pool = neotales.mysql.MysqlPool.new(
        neotales.mysql.MysqlPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.mysql.MysqlPool.close_all(move pool)

    var conn = pool.acquire()?
    assert pool.in_use_count() == 1u64
    let result = conn.query("SELECT 1 AS one")?
    assert result.rows[0u64].clone().get_i64("one")? == 1i64
    pool.release(move conn)
    assert pool.idle_count() == 1u64
}
```

On release, a broken or in-transaction connection is closed instead of pooled. A reusable connection is sent `COM_RESET_CONNECTION` so session state never leaks to the next borrower; if the reset fails, the connection is closed instead. `MysqlPoolConfig.with_validate_on_acquire(bool)` controls the `COM_PING` probe before a reused connection is handed out. Checkout past `max_size` fails rather than opening past the cap.

## Read typed values

```blood
assert row.clone().get_i64("id")? == 1i64
assert row.clone().get_str("email")? == "alice@example.com"
assert row.clone().get_f64("score")? == 1.5f64
assert row.clone().get_bool("flag")?
assert row.clone().get_blob("data")? == [1u8, 2u8]
assert row.clone().is_null("note")?
let by_index = row.clone().get_str_at(1u64)?
let opt = row.clone().get_opt_i64_at(0u64)?
```

Positional getters (`get_at`, `get_i64_at`, `get_str_at`, `get_f64_at`, `get_blob_at`, `is_null_at`, `get_opt_i64_at`) mirror the named ones for results where column order is more reliable than names; there is no positional bool getter, so read a boolean column through `get_bool(column)`. `MysqlResult.affected(n, id)`, `from_rows(rows)`, and `empty()` build results by hand.

## Handle errors and authentication failures

Failures are `MysqlError` values: `InvalidConfig` for bad configs and URLs, `Connection` for dial, TLS-mode, and framing failures, `Auth` for authentication failures (including the plaintext RSA guard and the `mysql_clear_password` TLS requirement), `Query` for server `ERR` packets, and `Protocol` for malformed packets. `describe(err)`, `kind(err)`, and `message(err)` render secret-free text; `MysqlError.is_constraint_violation(err)` and `is_constraint_code(code, sql_state)` classify constraint failures (unique, foreign key, check).

```blood
let tag = try {
    conn.query("SELECT * FROM missing_table")?
    "ran"
} catch {
    neotales.mysql.MysqlError.Query { .. } => "query",
    neotales.mysql.MysqlError.Auth { .. } => "auth",
    _ => ?,
}
```

The wire codec is public for tests and custom transports: packet framing (`frame_packet`, `try_decode_logical_packet`), handshake parsing and encoding (`parse_handshake_v10`, `HandshakeResponse41`), OK, ERR, and EOF packet parsing, column definition and row decoding (`decode_text_row`, `decode_binary_row`), statement encoders (`encode_com_query`, `encode_com_stmt_prepare`, `encode_com_stmt_execute`), and length-encoded integer helpers.

## Know the authentication limits

- `mysql_native_password` and `caching_sha2_password` scrambles are supported, including auth-switch requests and the caching fast-auth (`0x03`) and full-auth (`0x04`, RSA public key request, RSAES-OAEP-SHA1) exchanges. Auth rounds are capped at `MAX_AUTH_ROUNDS`.
- The plaintext RSA full-auth exchange is refused unless the host is a numeric loopback literal (`127.0.0.0/8` or `::1`; note that `localhost` does not count) or `allow_plaintext_rsa` is set. Network position is trusted, not the name.
- `mysql_clear_password` fails with `Auth("mysql_clear_password requires TLS")` because cleartext passwords are never sent without TLS, and this client has none.
- `SslMode.Require`, `VerifyCa`, and `VerifyFull` fail closed with `Connection("TLS upgrade requires tls.io")`. `Prefer` behaves exactly like `Disable`.
