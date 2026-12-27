# neotales.mysql

Connects to MySQL with text and binary protocol support, authentication, and a connection pool.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/mysql --name neotales.mysql
```

The client has no TLS transport: `SslMode.Require`, `VerifyCa`, and `VerifyFull` fail closed before dialing, and `Prefer` currently behaves exactly like `Disable` (plaintext). Plaintext authentication is unsafe outside trusted loopback use. Never `.clone()` a `MysqlConnection`: the clone aliases the raw file descriptor.

## What you can do

**Parse a connection URL without exposing its password.** 🐬 `MysqlUrl.parse` reads `mysql://user:pass@host:port/db?ssl_mode=disable` and honours `ssl_mode` (also `ssl-mode` and `sslmode`), `charset`, `collation`, and timeout keys. Unknown query keys fail closed. `describe()` omits the password.

```blood
let url = neotales.mysql.MysqlUrl.parse(
    "mysql://alice:secret@127.0.0.1:3306/shop?ssl_mode=disable")?
let config = url.config()
let safe_description = config.describe()
```

**Connect and run parameterized queries.** 🔌 Hosts must be IP literals. Parameterless statements run over the text protocol (`COM_QUERY`, which also covers DDL and transaction control); parameterized statements run prepared (`COM_STMT_PREPARE`, `COM_STMT_EXECUTE`, `COM_STMT_CLOSE`, always closing the statement).

```blood
provide { std.sys.Host } {
    let cfg = neotales.mysql.MysqlConfig
        .for_database("alice", "127.0.0.1", 3306u64, "shop")
        .with_password("secret")
        .with_ssl_mode(neotales.mysql.SslMode.Disable)
    var conn = neotales.mysql.MysqlConnection.connect(cfg)?
    defer conn.close()

    conn.execute("CREATE TABLE IF NOT EXISTS users (id INT PRIMARY KEY, email TEXT)")?
    let written = conn.execute_params(
        "INSERT INTO users (id, email) VALUES (?, ?)",
        [neotales.mysql.MysqlValue.int(1i64), neotales.mysql.MysqlValue.text("alice@example.com")],
    )?
    assert written.rows_affected == 1u64
    let result = conn.query_params(
        "SELECT email FROM users WHERE id = ?",
        [neotales.mysql.MysqlValue.int(1i64)],
    )?
    assert result.rows[0u64].clone().get_str("email")? == "alice@example.com"
}
```

**Drive transactions on the connection.** 🔁 `begin`, `commit`, and `rollback` send text-protocol transaction control, and `in_transaction()` reports the server status flag. `reset_connection()` clears session state (variables, temporary tables, autocommit, advisory locks) and rolls back any open transaction.

```blood
provide { std.sys.Host } {
    var conn = neotales.mysql.MysqlConnection.connect(cfg)?
    defer conn.close()
    conn.begin()?
    assert conn.in_transaction()
    conn.execute_params(
        "INSERT INTO users (id, email) VALUES (?, ?)",
        [neotales.mysql.MysqlValue.int(2i64), neotales.mysql.MysqlValue.text("ghost@example.com")],
    )?
    conn.rollback()?
    assert !conn.in_transaction()
}
```

**Pool connections.** 🏊 `MysqlPool` reuses idle connections after an optional validation probe. A connection that is broken or still in a transaction is closed instead of pooled; on release, reusable connections are reset with `COM_RESET_CONNECTION`. Checkout past `max_size` fails instead of blocking.

```blood
provide { std.sys.Host } {
    let pool = neotales.mysql.MysqlPool.new(
        neotales.mysql.MysqlPoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.mysql.MysqlPool.close_all(move pool)

    var conn = pool.acquire()?
    conn.ping()?
    let result = conn.query("SELECT 1 AS one")?
    assert result.rows[0u64].clone().get_i64("one")? == 1i64
    pool.release(move conn)
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../LICENSE.md)
