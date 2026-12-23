# neotales.db

The shared database API for `neotales/blood`: dialects, typed
values and rows, SQL builders, a schema builder, migrations, and
the unified `Db` service. Pure Blood over `std` only — no FFI, no
external fetches. Provider packages (`neotales.db.sqlite`,
`neotales.db.postgres`) supply real engines; this package supplies
everything they share.

> **Deferred backends:** only SQLite and PostgreSQL dialects exist
> today. Turso/libSQL, Cloudflare D1, Microsoft SQL Server
> (`mssql`), and MySQL/MariaDB (`mysql`) are tracked in
> [`lib/db/TODO.md`](../TODO.md) and noted on `Dialect`.

## Install

This package lives at `lib/db/api` in the `neotales/blood`
workspace:

```blood
Package { name: "neotales.db" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/db/api`.
Call items with the `neotales.db.` prefix.

## Concepts

- **`Dialect`** — `Sqlite` (`?` placeholders) or `Postgres`
  (`$1`, `$2`, …). Both quote identifiers with `"…"` (embedded
  quotes doubled) and support `RETURNING`.
- **`Value`** — `Null`, `Bool`, `Int(i64)`, `Float(f64)`,
  `Text(str)`, `Blob(Vec<u8>)`. No implicit coercion anywhere.
- **`Row`** — parallel `columns`/`values` with typed getters
  (`get_i64`, `get_str`, `get_bool`, `get_f64`, `get_blob`,
  `is_null`, `get`). Wrong type → `TypeMismatch`; missing column
  → `NotFound`.
- **`DbError`** — `Connection`, `Query`, `Schema`, `Migration`,
  `TypeMismatch`, `NotFound`, `ConstraintViolation`,
  `UnsupportedDialect`, `InvalidConfig`. Messages never echo
  secrets, passwords, or connection URLs.
- **`CompiledQuery`** — `(sql, params)` from every builder.

## Query builders

```blood
let q = neotales.db.select(.Postgres, "users")
    .columns(["id", "email"])
    .where_eq("status", neotales.db.Value.text("active"))
    .where_gt("age", neotales.db.Value.int(18i64))
    .order_by_desc("age")
    .limit(10u64)
    .build()?
// SELECT "id", "email" FROM "users" WHERE "status" = $1 AND "age" > $2
// ORDER BY "age" DESC LIMIT 10, params [Text(active), Int(18)]
```

`SelectBuilder` (`where_eq/gt/lt/ge/le/ne/in/null/not_null`,
`order_by[_desc]`, `limit`, `offset`), `InsertBuilder` (multi-row
`row`/`values`, `returning`), `UpdateBuilder` (`set`, conditions,
`returning`), and `DeleteBuilder` all compile to dialect-correct
placeholders. An empty `where_in` matches nothing (`1 = 0`).
`LIMIT`/`OFFSET` render as validated integer literals.

## Schema builder

```blood
let users = neotales.db.TableBuilder.new("users")
    .id()
    .string("email").unique().not_null()
    .integer("org_id").references("orgs")
    .boolean("active").default_val(neotales.db.Value.bool(true))
let plan = neotales.db.SchemaBuilder.new()
    .create_table(move users)
    .create_index("idx_users_org", "users", ["org_id"])
    .build()
let script = plan.to_script(neotales.db.Dialect.Sqlite)?
```

Column kinds: `id`, `integer`, `bigint`, `text`, `string`,
`boolean`, `real`, `blob`, `timestamp`; modifiers `not_null`,
`unique`, `default_val`, `references[_col]` apply to the most
recent column. `SchemaPlan.to_script(dialect)` fails on
column-less tables, duplicate columns, and empty identifiers.

## Migrations

```blood
let migration = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_users",
    up_sql: "CREATE TABLE users (id INTEGER);",
    down_sql: "DROP TABLE users;",
})
let checksum = migration.checksum()  // SHA-256 hex
let runner = neotales.db.MigrationRunner.new(.Sqlite)
let applied = runner.apply_all([migration])?      // needs { neotales.db.Db }
let rolled_back = runner.rollback([migration], 1u64)?
```

`MigrationRunner` creates `_neotales_migrations`, detects
SHA-256 checksum drift and applied-but-missing migrations,
applies pending `up` scripts in version order, and rolls back
the most recent `down` scripts. `MigrationPlan` holds the pure
planning logic (`statuses`, `pending`, `validate`) for tests
that never touch a database.

## The `Db` service

```blood
pub service Db {
    fn dialect() -> Dialect
    fn execute(sql: str, params: Vec<Value>) -> QueryResult fails { DbError }
    fn query(sql: str, params: Vec<Value>) -> QueryResult fails { DbError }
}
```

Provide a layer at the root — `Db.Memory` (canned
dialect/rows/affected count, for wiring tests) or a provider
layer — then call `Db.execute`/`Db.query`, the free
`execute`/`query` helpers, or `execute_compiled`/
`query_compiled` with builder output.

## Tests

```sh
blood test lib/db/api
```
