# neotales.mysql

Connects to MySQL with text and binary protocol support, authentication, and a connection pool.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/mysql --name neotales.mysql
```

## What you can do

**Parse a connection URL without exposing its password.** `describe()` omits the password. 🐬

```blood
let url = neotales.mysql.MysqlUrl.parse(
    "mysql://alice:secret@127.0.0.1:3306/shop?ssl_mode=disable")?
let config = url.config()
let safe_description = config.describe()
```

**Run a query through a connection pool.**

```blood
let pool = neotales.mysql.MysqlPool.new(config)
let connection = pool.acquire()?
let result = connection.query("SELECT 1")?
```

The client has no TLS transport. `SslMode.Require`, `VerifyCa`, and `VerifyFull` fail closed. Plaintext authentication is unsafe outside trusted loopback use.

## Licence

[MIT](../../LICENSE.md)
