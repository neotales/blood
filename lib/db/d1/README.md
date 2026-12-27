# neotales.db.d1

Connects Cloudflare D1 to the shared `neotales.db` query and migration APIs.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/d1 --name neotales.db.d1
```

## What you can do

**Provide the D1 database layer.** Use an HTTP endpoint for the built-in TCP transport. 🔌

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    assert neotales.db.Db.dialect() == .D1
    let runner = neotales.db.MigrationRunner.new(.D1)
    runner.apply_all(migrations)?
}
```

`Db.D1` uses plain TCP and rejects HTTPS because Blood has no TLS transport. Use `Db.D1WithTransport` when supplying another transport.

## Licence

[MIT](../../../LICENSE.md)
