# neotales.d1

Encodes Cloudflare D1 requests and results, and runs them through a configurable HTTP transport.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/d1 --name neotales.d1
```

## What you can do

**Create typed statements.** Values retain their explicit D1 type. 🌐

```blood
let statement = neotales.d1.D1Statement.new(
    "SELECT name FROM users WHERE id = ?",
    [neotales.d1.D1Value.Int(7i64)],
)
let body = neotales.d1.encode_statement(statement)?
```

**Configure the client.** Use a local HTTP endpoint for built-in TCP transport. HTTPS fails closed until Blood has TLS; transport-based methods delegate wire security to the supplied transport.

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
cfg.validate()?
```

## Licence

[MIT](../../LICENSE.md)
