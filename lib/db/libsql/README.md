# neotales.db.libsql

Adapts the libSQL Hrana client to the `neotales.db.Db` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/libsql --name neotales.db.libsql
```

## What you can do

**Convert database parameters for Hrana.** The adapter keeps query values in the libSQL client types. ✨

```blood
let values = neotales.db.libsql.to_hrana_params(params)
let statement = neotales.db.libsql.to_hrana_statement(compiled)
```

The adapter depends on `neotales.db` and `neotales.libsql`; provide the client transport and database services required by your application.

## Licence

[MIT](../../../LICENSE.md)
