# neotales.db

Defines the shared `Db` and `TxDb` services, typed values, SQL builders, schema plans, and migrations that every database provider implements.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/api --name neotales.db
```

## What you can do

**Run a parameterized query.** 🧩 Provide a provider layer (or `Db.Memory` in tests), then call `neotales.db.Db.query` with SQL in the provider dialect placeholders and a vector of `Value`s. Values are bound as typed parameters, never interpolated into SQL text.

```blood
pub fn user_count() -> u64 needs { neotales.db.Db } fails { neotales.db.DbError } {
    let rows = neotales.db.Db.query("SELECT id FROM users WHERE email = $1", [
        neotales.db.Value.text("a@example.com"),
    ])?
    rows.rows.len()
}
```

**Build a statement once, run it anywhere.** 🔎 The fluent builders render the right placeholder and quoting for a `Dialect` and return a `CompiledQuery`. Run it with `query_compiled` or `execute_compiled`, or read `compiled.sql` and `compiled.params` directly.

```blood
let compiled = neotales.db.select(.Postgres, "users")
    .columns(["id", "email"])
    .where_eq("email", neotales.db.Value.text("a@example.com"))
    .limit(10u64)
    .build()?
let found = neotales.db.query_compiled(compiled)?
```

**Create tables from a schema plan.** 🏗️ `SchemaBuilder` and `TableBuilder` render DDL per dialect. `statements(dialect)` gives one statement per table or index, `to_script(dialect)` joins them into a script.

```blood
let plan = neotales.db.SchemaBuilder.new()
    .create_table(
        neotales.db.TableBuilder.new("users").id().string("email").unique().not_null(),
    )
    .create_unique_index("users_email_uq", "users", ["email"])
    .build()
let script = plan.to_script(.Sqlite)?
```

**Apply migrations with drift detection.** 🧭 `MigrationRunner` records applied versions and SHA-256 checksums in `_neotales_migrations`, skips applied migrations, and reports drifted or missing ones through `status`.

```blood
let migration = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_users",
    up_sql: "CREATE TABLE users (id INTEGER PRIMARY KEY, email TEXT);",
    down_sql: "DROP TABLE users;",
})
provide { neotales.db.Db.Memory(neotales.db.MemoryState.new(.Sqlite, [])) } {
    let runner = neotales.db.MigrationRunner.new(.Sqlite)
    runner.apply_all([migration])?
}
```

**Use transactions where a provider implements them.** 🔁 `TxDb.begin` returns a linear `DbTx` handle that `commit` or `rollback` consumes exactly once. Only some providers implement `TxDb`; check the provider reference before relying on it.

```blood
provide { neotales.db.TxDb.Memory(neotales.db.MemoryState.new(.Postgres, [])) } {
    let tx = neotales.db.TxDb.begin(.ReadCommitted)?
    neotales.db.TxDb.execute("INSERT INTO users (email) VALUES ($1)", [
        neotales.db.Value.text("a@example.com"),
    ])?
    neotales.db.TxDb.commit(move tx)?
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
