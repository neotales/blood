# neotales.db.mysql

Adapts the `neotales.mysql` client to the shared `neotales.db` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/mysql --name neotales.db.mysql
```

## What you can do

**Run parameterized queries.** `MysqlDb` opens one connection and serializes statements. Hosts must be IP literals. 🐬

```blood
let cfg = neotales.db.mysql.config_from_url("mysql://alice:secret@127.0.0.1:3306/shop")?
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    let result = neotales.db.query(
        "SELECT email FROM users WHERE id = ?",
        [neotales.db.Value.int(1i64)],
    )?
    assert result.rows[0u64].clone().get_str("email")? == "alice@example.com"
}
```

The adapter has no connection pool or transaction service. The underlying client has no TLS support; its `SslMode.Require`, `VerifyCa`, and `VerifyFull` modes fail closed, while `Prefer` uses plaintext.

## Licence

[MIT](../../../LICENSE.md)
