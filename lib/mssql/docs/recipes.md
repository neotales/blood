# neotales.mssql recipes

Back to the [README](../README.md). See also the [reference](reference.md). For the shared `neotales.db` service, see `neotales.db.mssql`.

## Configure the connection

`MssqlConfig.new()` defaults to `localhost:1433`, `encrypt=not_supported`, packet size 4096, and finite connect and I/O timeouts (never infinite). `for_database(user, host, port, database)` fills the addressing fields. Hosts must be IP literals: the dial path parses an IP address and fails with a generic connection error for a name, so resolve hostnames before connecting.

```blood
let cfg = neotales.mssql.MssqlConfig
    .for_database("sa", "127.0.0.1", 1433u64, "master")
    .with_password("BloodTest123!")
    .with_encrypt(neotales.mssql.EncryptMode.Off)
    .with_app_name("my-app")
    .with_connect_timeout_ms(5000u64)
    .with_io_timeout_ms(30000u64)
    .with_packet_size(4096u16)
    .with_max_message_bytes(4194304u64)
cfg.validate()?
let shown = cfg.describe()
```

Plaintext login (password obfuscated, not encrypted) is loopback-only unless `.with_allow_remote_plaintext(true)` is set. `EncryptMode.On` and `EncryptMode.Strict` fail closed before dialing. `cfg.zeroize()` clears the retained password from a config copy.

Or parse a URL. Honoured query keys include `encrypt`, `trust_server_certificate`, `app_name`, `packet_size`, timeouts, `allow_remote_plaintext`, and credential overrides; unknown or duplicate keys fail closed with `InvalidConfig` rather than silently keeping the plaintext default. The plaintext and weak-auth opt-ins are taken from a URL only when spelled out there, never inferred.

```blood
let url = neotales.mssql.MssqlUrl.parse(
    "mssql://sa:BloodTest123!@127.0.0.1:1433/master?encrypt=off&trust_server_certificate=true")?
let cfg = url.config()
let shown = url.describe()
```

## Connect and run statements

```blood
provide { std.sys.Host } {
    var conn = neotales.mssql.MssqlConnection.connect(cfg)?
    defer conn.close()

    let rows = conn.query_simple("SELECT 1 AS one")?
    assert rows[0u64].clone().get_i64("one")? == 1i64

    conn.execute("INSERT INTO items (id, name) VALUES (@p1, @p2)", [
        neotales.mssql.TdsValue.int(1i64),
        neotales.mssql.TdsValue.text("widget"),
    ])?
    let affected = conn.execute_simple("UPDATE items SET name = 'gadget' WHERE id = 1")?
    let found = conn.query("SELECT name FROM items WHERE id = @p1", [
        neotales.mssql.TdsValue.int(1i64),
    ])?
    assert found[0u64].clone().get_str("name")? == "gadget"

    let combined = conn.run("SELECT name FROM items WHERE id = @p1", [
        neotales.mssql.TdsValue.int(1i64),
    ])?
    assert combined.rows_affected == 1u64
    assert conn.spid() != 0u16
    assert conn.database() == "master"
    assert conn.packet_size() == 4096u16
}
```

`query` and `execute` bind parameters through RPC `sp_executesql` (`@p1`, `@p2`, and so on, each `@p1` also usable more than once in the SQL). `query_simple` and `execute_simple` send a `SQL_BATCH` with no parameters. `run(sql, params)` returns the full `MssqlResult` (rows plus affected count). A failed statement (an `ERROR` token) is drained to its closing `DONE` before the error surfaces, so the connection stays usable after a plain SQL mistake; transport failures poison it (`is_poisoned`).

## Drive a transaction

```blood
provide { std.sys.Host } {
    var conn = neotales.mssql.MssqlConnection.connect(cfg)?
    defer conn.close()

    conn.begin()?
    assert conn.transaction_descriptor() != 0u64
    conn.execute("INSERT INTO items (id, name) VALUES (@p1, @p2)", [
        neotales.mssql.TdsValue.int(2i64),
        neotales.mssql.TdsValue.text("ghost"),
    ])?
    conn.rollback()?
    assert conn.transaction_descriptor() == 0u64
}
```

`begin()` starts a transaction and learns its descriptor from the `ENVCHANGE` token; every following `SQL_BATCH` and RPC request carries that descriptor in its `ALL_HEADERS` block. If a statement inside the transaction fails, the server may leave the transaction doomed: check `is_poisoned` and `transaction_descriptor()` before trusting the connection, and let the pool discard it.

## Pool connections

```blood
provide { std.sys.Host } {
    let pool = neotales.mssql.MssqlPool.new(
        neotales.mssql.MssqlPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.mssql.MssqlPool.close_all(move pool)

    var conn = pool.acquire()?
    assert pool.in_use_count() == 1u64
    let rows = conn.query_simple("SELECT 1 AS one")?
    assert rows[0u64].clone().get_i64("one")? == 1i64
    pool.release(move conn)
    assert pool.idle_count() == 1u64
}
```

Checkout past `max_size` fails with `Connection("pool exhausted")`. A connection that is closed, poisoned, or still carrying a transaction descriptor is closed on release instead of being pooled. `MssqlPoolConfig.with_validate_on_acquire(bool)` controls the `SELECT 1` probe before a reused connection is handed out. `conn.ping()` runs that probe on a single connection.

## Read typed values

```blood
assert row.clone().get_i64("id")? == 1i64
assert row.clone().get_str("name")? == "widget"
assert row.clone().get_f64("score")? == 1.5f64
assert row.clone().get_bool("flag")?
assert row.clone().get_blob("data")? == [1u8, 2u8]
assert row.clone().is_null("note")?
let by_index = row.clone().get_at(0u64)?
let maybe = row.clone().try_get("missing")
```

`MssqlRow.new(columns, values)` and `MssqlResult.from_rows(rows)` (or `MssqlResult.affected(n)`) build results by hand. SQL Server can return duplicate column names; `get` then fails closed instead of silently returning the first match. Use `get_at` and `is_null_at` for positional access.

## Use the wire codec directly

For protocol tests and custom transports, the codec pieces are public: `PacketAssembler.new()` with `feed`, `feed_vec`, and `next_message`, `decode_packet`, `encode_prelogin` and `decode_prelogin`, `encode_login7`, `encode_sql_batch`, `encode_rpc_executesql`, `parse_tokens`, and `TokenStream` with its `columns()` view. `obfuscate_password` and `deobfuscate_password` are the LOGIN7 password transforms. `encode_packets` fragments a payload to the negotiated packet size. `prelogin_encryption_plaintext_ok(byte)` reports whether a server prelogin encryption byte may proceed in plaintext (only explicit `ENCRYPT_OFF` and `ENCRYPT_NOT_SUP` may).

## Handle errors

Failures are `MssqlError` values: `InvalidConfig` for bad configs and URLs, `Connection` for dial, timeout, and pool-exhaustion failures, `Auth` for login rejections, `Query` for server `ERROR` tokens (carrying the SQL Server error number), and `Protocol` for malformed TDS. `describe(err)` renders one secret-free line, `kind(err)` returns the stable tag, and no error message echoes the password.

```blood
let tag = try {
    conn.query_simple("SELECT * FROM missing_table")?
    "ran"
} catch {
    neotales.mssql.MssqlError.Query { .. } => "query",
    _ => ?,
}
```
