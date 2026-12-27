# neotales.libsql

A standalone Hrana v2 and v3 HTTP client and codec for libSQL and Turso servers over plain HTTP/1.1.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/libsql --name neotales.libsql
```

This package has no dependency on `neotales.db`. TLS endpoints such as `libsql://`, `https://`, and `wss://` fail closed with `LibsqlError.Connection` in `LibsqlClient.new`; an auth token over plaintext is accepted only for loopback hosts. A TLS endpoint never falls back to plaintext.

## What you can do

**Build a config from a URL.** 🌐 `LibsqlConfig.from_url` parses `http://`, `libsql://`, `https://`, `ws://`, and `wss://` forms, and `describe()` redacts the auth token. `LibsqlConfig.new(host, port)` builds one directly.

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_timeout_ms(5000u64)
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
let described = cfg.describe()
```

**Run statements and batches.** 📦 `execute` runs a statement without returning rows, `query` returns them, and `batch` runs many statements as one atomic server-side Hrana batch. Parameters are `?`-style with `HranaValue`s.

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?
    client.execute("INSERT INTO items (name) VALUES (?)", [neotales.libsql.HranaValue.text("widget")])?
    let found = client.query("SELECT name FROM items WHERE id = ?", [neotales.libsql.HranaValue.int(1i64)])?
    let batched = client.batch([
        neotales.libsql.HranaStatement.new("INSERT INTO items (name) VALUES (?)", [neotales.libsql.HranaValue.text("gadget")]),
    ])?
}
```

**Run statements in a transaction.** 🔁 `begin()` opens an interactive transaction on a Hrana baton session. `commit()` and `rollback()` close it; using a closed transaction fails.

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?
    var tx = client.begin()?
    tx.execute("INSERT INTO items (id) VALUES (?)", [neotales.libsql.HranaValue.int(2i64)])?
    let seen = tx.query("SELECT name FROM items WHERE id = ?", [neotales.libsql.HranaValue.int(2i64)])?
    tx.commit()?
}
```

**Run SQL scripts without results.** 📜 `sequence(sql)` executes a script of statements and discards results, which suits schema setup over one connection.

```blood
provide { std.sys.Host } {
    let client = neotales.libsql.LibsqlClient.new(cfg)?
    client.sequence("CREATE TABLE IF NOT EXISTS items (id INTEGER PRIMARY KEY, name TEXT); INSERT INTO items (name) VALUES ('widget');")?
}
```

**Pool clients.** 🏊 `LibsqlPool` reuses clients up to `max_size`; a reused client passes a `SELECT 1` validation probe first when validation is on.

```blood
provide { std.sys.Host } {
    let pool = neotales.libsql.LibsqlPool.new(
        neotales.libsql.LibsqlPoolConfig.new(cfg).with_max_size(2u64))?
    var client = pool.acquire()?
    client.execute("INSERT INTO items (name) VALUES (?)", [neotales.libsql.HranaValue.text("widget")])?
    pool.release(move client)
    pool.close_all()
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../LICENSE.md)
