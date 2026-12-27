# neotales.db

Defines shared database types, SQL builders, migrations, and the `Db` service used by database providers.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/api --name neotales.db
```

## What you can do 🧩

**Run a parameterized query.** The `Db` service takes SQL and a vector of typed values.

```blood
pub fn user_count() -> u64 needs { neotales.db.Db } fails { neotales.db.DbError } {
    let rows = neotales.db.Db.query("select id from users where email = $1", [
        neotales.db.Value.text("a@example.com"),
    ])?
    rows.rows.len()
}
```

## Licence

[MIT](../../../LICENSE.md)
