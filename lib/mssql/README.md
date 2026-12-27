# neotales.mssql

Standalone pure Blood Microsoft SQL Server support with a TDS 7.4 codec, a live TCP client, and a bounded connection pool.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/mssql --name neotales.mssql
```

This package has no dependency on `neotales.db`. `EncryptMode.On` and `EncryptMode.Strict` fail closed because no TLS transport is wired in. Plaintext authentication to a non-loopback host requires `with_allow_remote_plaintext(true)`. Blood is pre-alpha, so do not use this package with production secrets.

## What you can do

**Parse a connection URL.** 🔗 `describe()` redacts the password.

```blood
let url = neotales.mssql.MssqlUrl.parse(
    "mssql://sa:BloodTest123!@db.internal:1433/master?encrypt=off&trust_server_certificate=true")?
let cfg = url.config()
let shown = cfg.describe()
```

**Connect and query.** 🗄️ Parameters bind through `sp_executesql` with `@p1`, `@p2`, and similar placeholders.

```blood
provide { std.sys.Host } {
    let cfg = neotales.mssql.MssqlConfig
        .for_database("sa", "127.0.0.1", 1433u64, "master")
        .with_password("BloodTest123!")
    let conn = neotales.mssql.MssqlConnection.connect(cfg)?

    let rows = conn.query_simple("SELECT 1 AS one")?
    assert rows[0].clone().get_i64("one")? == 1i64

    conn.execute("INSERT INTO items (id, name) VALUES (@p1, @p2)",
        [neotales.mssql.TdsValue.int(1i64), neotales.mssql.TdsValue.text("widget")])?
    let found = conn.query("SELECT name FROM items WHERE id = @p1",
        [neotales.mssql.TdsValue.int(1i64)])?
    assert found[0].clone().get_str("name")? == "widget"

    conn.begin()?
    conn.execute_simple("INSERT INTO items (id, name) VALUES (2, 'ghost')")?
    conn.rollback()?
    conn.close()
}
```

**Pool connections.** 🏊 Checkout past `max_size` fails with `Connection("pool exhausted")` instead of blocking. Reused connections pass a `SELECT 1` check first.

```blood
provide { std.sys.Host } {
    let cfg = neotales.mssql.MssqlConfig
        .for_database("sa", "127.0.0.1", 1433u64, "master")
        .with_password("BloodTest123!")
    let pool = neotales.mssql.MssqlPool.new(
        neotales.mssql.MssqlPoolConfig.new(cfg).with_max_size(2u64))?

    let conn = pool.acquire()?
    assert conn.query_simple("SELECT 1 AS one")?[0].clone().get_i64("one")? == 1i64
    pool.release(move conn)
    pool.close_all()
}
```

## Licence

[MIT](../../LICENSE.md)
