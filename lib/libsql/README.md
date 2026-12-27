# neotales.libsql

A standalone Hrana v2 and v3 HTTP client and codec for libSQL and Turso servers over plain HTTP/1.1.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/libsql --name neotales.libsql
```

This package has no dependency on `neotales.db`. TLS endpoints such as `libsql://`, `https://`, and `wss://` fail closed with `LibsqlError.Connection` in `LibsqlClient.new`. A TLS endpoint never falls back to plaintext.

## What you can do

**Build a config from a URL.** 🌐 `describe()` redacts the auth token.

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
let described = cfg.describe()
```

**Run statements in a transaction.** 🔁 `commit()` and `rollback()` close the transaction.

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
let client = neotales.libsql.LibsqlClient.new(cfg)?
let tx = client.begin()?
tx.execute("INSERT INTO \"items\" (\"id\") VALUES (?)", [neotales.libsql.HranaValue.int(2i64)])?
let seen = tx.query("SELECT \"name\" FROM \"items\" WHERE \"id\" = ?", [neotales.libsql.HranaValue.int(2i64)])?
tx.commit()?
```

**Pool clients.** 🏊 Releasing a client returns it to the pool. A later `acquire()` reuses it after a `SELECT 1` validation probe.

```blood
provide { std.sys.Host } {
    let cfg = neotales.libsql.LibsqlConfig
        .from_url("http://127.0.0.1:8080")?
        .with_auth_token("my-token")
        .with_timeout_ms(5000u64)
        .with_hrana_version(neotales.libsql.HranaVersion.V3)
    let pool = neotales.libsql.LibsqlPool.new(
        neotales.libsql.LibsqlPoolConfig.new(cfg).with_max_size(2u64))?
    let client = pool.acquire()?
    client.execute("INSERT INTO \"items\" (\"name\") VALUES (?)", [neotales.libsql.HranaValue.text("widget")])?
    pool.release(move client)
    pool.close_all()
}
```

## Licence

[MIT](../../LICENSE.md)
