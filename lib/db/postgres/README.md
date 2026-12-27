# neotales.db.postgres

Provides PostgreSQL connections, pooling, and `neotales.db` service layers over the PostgreSQL wire protocol.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/postgres --name neotales.db.postgres
```

TLS is not available in the current Blood transport. `SslMode.Require`, `VerifyCa`, and `VerifyFull` fail closed before dialing, and Blood crypto is unaudited and pre-alpha.

## What you can do

**Parse a connection URL.** 🐘 `PgUrl.parse` reads `postgres://user:pass@host:port/db?sslmode=...` and `application_name`, rejects duplicate or unknown query keys, and `config()` converts it to a `PgConfig`. `describe()` on both types redacts the password and never takes the plaintext or weak-auth opt-ins from a URL.

```blood
let config = neotales.db.postgres.PgUrl.parse("postgres://user:pass@127.0.0.1:5432/app")?.config()
assert config.database == "app"
let shown = neotales.db.postgres.PgConfig.describe(config)
```

**Connect directly and run parameterized statements.** 🔌 `PgConnection.connect` dials by IP literal, runs the cleartext, MD5, or SCRAM-SHA-256 handshake, and gives you `query`, `query_params`, `execute`, and `execute_params`. Parameters use `$1`, `$2`, and so on.

```blood
provide { std.sys.Host } {
    let cfg = neotales.db.postgres.PgConfig
        .for_database("app", "127.0.0.1", 5432u64, "app")
        .with_password("secret")
        .with_ssl_mode(neotales.db.postgres.SslMode.Disable)
    var conn = neotales.db.postgres.PgConnection.connect(cfg)?
    defer neotales.db.postgres.PgConnection.close(move conn)
    let rows = conn.query_params(
        "SELECT email FROM users WHERE id = $1",
        [neotales.db.Value.int(7i64)],
    )?
    assert rows[0u64].clone().get_str("email")? == "a@example.com"
}
```

**Provide the database service.** 🧩 `PgDb` adapts one connection to `neotales.db.Db`. A parameterless multi-statement script runs over the simple query protocol. The connection closes when the `provide` block exits.

```blood
provide { std.sys.Host, neotales.db.postgres.PgDb(cfg) } {
    let rows = neotales.db.Db.query("SELECT name FROM items WHERE id = $1", [
        neotales.db.Value.int(1i64),
    ])?
    assert rows.rows[0u64].clone().get_str("name")? == "widget"
}
```

**Run transactions through `PgTxDb`.** 🔁 `PgTxDb` implements `neotales.db.TxDb` on its layer connection: `begin` at an isolation level, then `commit` or `rollback` consuming the linear handle. Committing an aborted transaction fails instead of reporting success, and a second `begin` while one is active fails closed.

```blood
provide { std.sys.Host, neotales.db.postgres.PgTxDb(cfg) } {
    let tx = neotales.db.TxDb.begin(.ReadCommitted)?
    neotales.db.TxDb.execute("INSERT INTO items (id, name) VALUES ($1, $2)", [
        neotales.db.Value.int(10i64),
        neotales.db.Value.text("ghost"),
    ])?
    neotales.db.TxDb.commit(move tx)?
}
```

**Pool connections.** 🏊 `PgPool` reuses idle connections after a `SELECT 1` validation probe and refuses checkout past `max_size` with a `pool exhausted` connection error instead of blocking or opening an unpooled connection.

```blood
provide { std.sys.Host } {
    let pool = neotales.db.postgres.PgPool.new(
        neotales.db.postgres.PgPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.db.postgres.PgPool.close_all(move pool)
    var conn = pool.acquire()?
    let rows = conn.query("SELECT 1 AS one")?
    assert rows[0u64].clone().get_i64("one")? == 1i64
    pool.release(move conn)
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
