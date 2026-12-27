# neotales.db.postgres

Provides PostgreSQL connections, pooling, and `neotales.db` service layers over the PostgreSQL wire protocol.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/postgres --name neotales.db.postgres
```

TLS is not available in the current Blood transport. TLS-required modes fail closed, and Blood crypto is unaudited.

## What you can do 🐘

**Parse a connection URL.** URL descriptions redact passwords.

```blood
let config = neotales.db.postgres.PgConfig.from_url("postgres://user:pass@127.0.0.1/app")?
assert config.database == "app"
```

**Provide the database service.** Construct a pool and install its layer for `neotales.db.Db`.

```blood
provide { neotales.db.postgres.PgDb(config) } {
    let rows = neotales.db.Db.query("select 1", [])?
}
```

## Licence

[MIT](../../../LICENSE.md)
