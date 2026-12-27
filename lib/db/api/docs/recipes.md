# neotales.db recipes

Back to the [README](../README.md). See also the [reference](reference.md).

## Run a query on the provided layer

Provide a layer at the top of the function that needs the database, then call the service. `Db.Memory` is the in-process test layer: every `query` returns the canned rows and every `execute` returns the canned affected count, and nothing is stored.

```blood
pub fn list_users() -> Vec<neotales.db.Row> needs { neotales.db.Db } fails { neotales.db.DbError } {
    let result = neotales.db.Db.query(
        "SELECT id, email FROM users WHERE status = $1 ORDER BY id",
        [neotales.db.Value.text("active")],
    )?
    result.rows
}

provide { neotales.db.Db.Memory(state) } {
    let rows = list_users()?
}
```

The free helpers `neotales.db.query`, `neotales.db.execute`, `neotales.db.query_compiled`, and `neotales.db.execute_compiled` forward to the same service methods. Use whichever form reads better at the call site.

## Read typed values from a row

Rows expose parallel `columns` and `values` vectors. The typed getters fail with `DbError.TypeMismatch` on a wrong type, a missing column, or an ambiguous duplicate column name.

```blood
let rows = neotales.db.Db.query("SELECT id, email, score FROM users", [])?
var total: i64 = 0i64
for row in rows.rows {
    let id = row.clone().get_i64("id")?
    let email = row.clone().get_str("email")?
    if row.clone().is_null("score") {
        continue
    }
    let score = row.clone().get_f64("score")?
    total += id
    assert !email.is_empty()
}
```

Getters available on `Row`: `get`, `get_i64`, `get_f64`, `get_str`, `get_bool`, `get_blob`, and `is_null`. `Row.try_new(columns, values)` rejects mismatched slice lengths and duplicate column names at construction.

## Build statements with the fluent builders

Builders take the dialect explicitly, validate identifiers through `Dialect.quote_ident`, and fail at `build()` when a row width does not match the column list or a placeholder would be left unbound.

```blood
let inserted = neotales.db.insert_into(.Sqlite, "users", ["email", "age"])
    .row([neotales.db.Value.text("a@example.com"), neotales.db.Value.int(31i64)])
    .returning(["id"])
    .build()?

let updated = neotales.db.update(.Postgres, "users")
    .set("age", neotales.db.Value.int(32i64))
    .where_eq("id", neotales.db.Value.int(7i64))
    .build()?

let deleted = neotales.db.delete_from(.Mysql, "users")
    .where_lt("last_seen_at", neotales.db.Value.text("2024-01-01"))
    .build()?
```

Notes that matter in practice:

- `InsertBuilder.row` and `InsertBuilder.values` both append a row of values.
- `UpdateBuilder` and `DeleteBuilder` require a filter, or an explicit `.unfiltered()`, before they build.
- `SelectBuilder` supports `columns`, the `where_*` family (`where_eq`, `where_ne`, `where_gt`, `where_ge`, `where_lt`, `where_le`, `where_in`, `where_null`, `where_not_null`), `order_by`, `order_by_desc`, `limit`, and `offset`.
- `returning(columns)` is rejected at build time for dialects where `Dialect.supports_returning` is false (MySQL, SQL Server, ClickHouse).

## Render a schema plan

```blood
let plan = neotales.db.SchemaBuilder.new()
    .create_table(
        neotales.db.TableBuilder.new("posts")
            .id()
            .integer("author_id")
            .text("title")
            .not_null()
            .references("users")
            .on_delete(.Cascade),
    )
    .create_index("posts_author_idx", "posts", ["author_id"])
    .build()

for stmt in plan.statements(.Postgres)? {
    neotales.db.Db.execute(stmt, [])?
}
let whole_script = plan.to_script(.Postgres)?
```

`TableBuilder` column helpers: `id`, `integer`, `bigint`, `string`, `varchar(name, len)`, `text`, `real`, `boolean`, `timestamp`, `blob`, `var_binary(name, len)`, and `fixed_binary(name, len)`. Column modifiers: `not_null`, `unique`, `default_val`, `references`, `references_col`, `on_delete`, and `check_sql`. `alter_table_add_column` adds one column to an existing table; `drop_table` and `drop_table_if_exists` drop tables. `OnDelete` variants are `Restrict`, `Cascade`, and `SetNull` (`SetNull` requires a nullable column).

## Apply and roll back migrations

```blood
let m1 = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_users",
    up_sql: "CREATE TABLE users (id INTEGER PRIMARY KEY, email TEXT);",
    down_sql: "DROP TABLE users;",
})

provide { neotales.db.Db.Memory(neotales.db.MemoryState.new(.Sqlite, [])) } {
    let runner = neotales.db.MigrationRunner.new(.Sqlite)
    runner.ensure_table()?
    let before = runner.status([m1])?
    let applied = runner.apply_all([m1])?
    let rolled_back = runner.rollback([m1], 1u64)?
}
```

`MigrationRunner` also offers `applied()`, `plan(modules)` for a dry run over `MigrationModule`s, `apply_modules(modules)`, and `rollback_module(module, steps)`. `MigrationPlan.new(migrations)` validates a plan on its own (duplicate or out-of-order versions fail) and computes `pending`, `statuses`, and `validate` against an applied list. Checksums are SHA-256 over a domain tag plus length-framed `version`, `name`, `up_sql`, and `down_sql`, so editing any field after applying shows up as `MigrationStatus.Drifted`.

Per-dialect SQL: wrap a migration or a check expression in `DialectSql` and pick the right variant per dialect.

```blood
let sql = neotales.db.DialectSql.new()
    .default("CREATE TABLE t (id INTEGER PRIMARY KEY)")
    .postgres("CREATE TABLE t (id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY)")
let rendered = sql.resolve(.Postgres)?
let m = neotales.db.DialectMigration.simple("0002", "create_t", sql)
```

`run_seeders(dialect, seeders)` executes `Seeder` values built with `Seeder.new(name, sql)`.

## Run a batch

`execute_batch` runs compiled statements in order and stops at the first failure. Earlier statements stay executed, so wrap the batch in a `TxDb` transaction when atomicity matters.

```blood
let results = neotales.db.execute_batch([
    neotales.db.insert_into(.Sqlite, "t", ["v"]).row([neotales.db.Value.text("a")]).build()?,
    neotales.db.insert_into(.Sqlite, "t", ["v"]).row([neotales.db.Value.text("b")]).build()?,
])?
```

## Handle errors without leaking secrets

Every failure is a `DbError` with a stable `kind()` tag: `connection`, `query`, `schema`, `migration`, `type_mismatch`, `not_found`, `constraint_violation`, `unsupported_dialect`, or `invalid_config`. Messages are built to be free of credentials and parameter values.

```blood
let found = try {
    neotales.db.Db.query("SELECT email FROM users WHERE id = $1", [neotales.db.Value.int(7i64)])?
    "ok"
} catch {
    neotales.db.DbError.NotFound { .. } => "missing",
    neotales.db.DbError.ConstraintViolation { .. } => "conflict",
    e => fail e,
}
```

Use `DbError.describe_redacted(err)` at a trust boundary: it returns only the kind and the message length, never the message text. `Value.describe_redacted`, `Row.describe_redacted`, and `CompiledQuery.describe_redacted` follow the same rule for logging.
