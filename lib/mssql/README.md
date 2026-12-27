# neotales.mssql

Standalone pure Blood Microsoft SQL Server support with a TDS 7.4 codec, a live TCP client, and a bounded connection pool.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/mssql --name neotales.mssql
```

This package has no dependency on `neotales.db`. `EncryptMode.On` and `EncryptMode.Strict` fail closed because no TLS transport is wired in, and plaintext authentication to a non-loopback host requires `with_allow_remote_plaintext(true)`. Blood is pre-alpha, so do not use this package with production secrets.

## What you can do

**Parse a connection URL.** 🔗 `MssqlUrl.parse` reads `mssql://user:pass@host:port/database?encrypt=...` and rejects duplicate or unknown query keys. `config()` converts to `MssqlConfig`, and `describe()` on both types redacts the password.

```blood
let url = neotales.mssql.MssqlUrl.parse(
    "mssql://sa:BloodTest123!@db.internal:1433/master?encrypt=off&trust_server_certificate=true")?
let cfg = url.config()
let shown = cfg.describe()
```

**Connect and query.** 🗄️ Hosts must be IP literals (the client does not resolve names). Parameters bind through `sp_executesql` with `@p1`, `@p2`, and similar placeholders; parameterless SQL runs as a `SQL_BATCH`.

```blood
provide { std.sys.Host } {
    let cfg = neotales.mssql.MssqlConfig
        .for_database("sa", "127.0.0.1", 1433u64, "master")
        .with_password("BloodTest123!")
    var conn = neotales.mssql.MssqlConnection.connect(cfg)?

    let rows = conn.query_simple("SELECT 1 AS one")?
    assert rows[0u64].clone().get_i64("one")? == 1i64

    conn.execute("INSERT INTO items (id, name) VALUES (@p1, @p2)",
        [neotales.mssql.TdsValue.int(1i64), neotales.mssql.TdsValue.text("widget")])?
    let found = conn.query("SELECT name FROM items WHERE id = @p1",
        [neotales.mssql.TdsValue.int(1i64)])?
    assert found[0u64].clone().get_str("name")? == "widget"

    conn.begin()?
    conn.execute_simple("INSERT INTO items (id, name) VALUES (2, 'ghost')")?
    conn.rollback()?
    conn.close()
}
```

**Drive transactions on the connection.** 🔁 Every packet carries the transaction descriptor learned from `ENVCHANGE` tokens, so statements between `begin()` and `commit()` or `rollback()` run inside the transaction. `transaction_descriptor()` reports the active descriptor (0 when idle).

```blood
provide { std.sys.Host } {
    var conn = neotales.mssql.MssqlConnection.connect(cfg)?
    defer conn.close()
    conn.begin()?
    assert conn.transaction_descriptor() != 0u64
    conn.execute_simple("INSERT INTO items (id, name) VALUES (3, 'widget')")?
    conn.commit()?
}
```

**Pool connections.** 🏊 Checkout past `max_size` fails with a pool exhausted connection error instead of blocking. Reused connections pass a `SELECT 1` check first, and a connection returned mid-transaction is closed rather than pooled.

```blood
provide { std.sys.Host } {
    let cfg = neotales.mssql.MssqlConfig
        .for_database("sa", "127.0.0.1", 1433u64, "master")
        .with_password("BloodTest123!")
    let pool = neotales.mssql.MssqlPool.new(
        neotales.mssql.MssqlPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.mssql.MssqlPool.close_all(move pool)

    var conn = pool.acquire()?
    assert conn.query_simple("SELECT 1 AS one")?[0u64].clone().get_i64("one")? == 1i64
    pool.release(move conn)
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../LICENSE.md)
