# neotales.db

The shared database API for `neotales/blood`: dialects, typed
values and rows, SQL builders, a schema builder, migrations, and
the unified `Db` service. Pure Blood over `std` only — no FFI, no
external fetches. Provider packages supply real engines
(`neotales.db.sqlite`, `neotales.db.postgres`,
`neotales.db.mysql`, `neotales.db.mssql`, `neotales.db.d1`,
`neotales.db.libsql`, `neotales.db.clickhouse`); this package
supplies everything they share.

## Install

This package lives at `lib/db/api` in the `neotales/blood`
workspace:

```blood
Package { name: "neotales.db" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood --path lib/db/api`.
Call items with the `neotales.db.` prefix.

## Concepts

- **`Dialect`** — all seven dialects below. MariaDB is aliased to
  `Mysql` (see [`lib/db/TODO.md`](../TODO.md)).

  | Dialect | Placeholders | Identifier quoting | `RETURNING` |
  | --- | --- | --- | --- |
  | `Sqlite` | `?` | `"ident"` (doubled `"`) | yes |
  | `Postgres` | `$1`, `$2`, … | `"ident"` (doubled `"`) | yes |
  | `Mysql` | `?` | `` `ident` `` (doubled `` ` ``) | no |
  | `Mssql` | `@p1`, `@p2`, … | `[ident]` (doubled `]`) | no |
  | `D1` | `?` | `"ident"` (doubled `"`) | yes |
  | `Libsql` | `?` | `"ident"` (doubled `"`) | yes |
  | `Clickhouse` | `?` (rewritten to `{pN:Type}` by the provider) | `` `ident` `` (backslash-escaped) | no |

  ClickHouse identifier quoting escapes `\` as `\\` and `` ` ``
  as `` \` `` because ClickHouse treats `\` as an escape inside
  backtick-quoted identifiers. `quote_ident` rejects empty
  identifiers, identifiers over 128 bytes, and any ASCII control
  character (`< 0x20`, `0x7F`, including NUL) with
  `InvalidConfig`.

- **`Value`** — `Null`, `Bool`, `Int(i64)`, `Float(f64)`,
  `Text(str)`, `Blob(Vec<u8>)`. No implicit coercion anywhere.
  `Value.to_literal(dialect)` is fallible: NUL bytes in text
  (and `0x1A` on MySQL) and non-finite floats (`NaN`, `±Inf`)
  are rejected with `TypeMismatch`. Blob literals are
  dialect-valid (`X'…'` on SQLite/MySQL/D1/libSQL,
  `'\x…'::bytea` on PostgreSQL, `unhex('…')` on ClickHouse,
  `0x…`/`0x0` for empty on SQL Server); backslashes double on
  MySQL/ClickHouse text, and non-ASCII SQL Server text gets an
  `N'…'` prefix.
- **`Row`** — parallel `columns`/`values` with typed getters
  (`get_i64`, `get_str`, `get_bool`, `get_f64`, `get_blob`,
  `is_null`, `get`). Wrong type → `TypeMismatch`; missing column
  → `NotFound`. `Row.try_new` validates equal slice lengths and
  duplicate names at construction; the legacy `Row.new` keeps
  its signature for provider compatibility, but getters still
  fail closed on mismatched or ambiguously-named rows.
- **`DbError`** — `Connection`, `Query`, `Schema`, `Migration`,
  `TypeMismatch`, `NotFound`, `ConstraintViolation`,
  `UnsupportedDialect`, `InvalidConfig`. Messages never echo
  secrets, passwords, or connection URLs. For trust boundaries,
  `describe_redacted` on `DbError`/`Value`/`Row`/`CompiledQuery`
  prints kinds and sizes only.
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
`order_by[_desc]` (ascending by default), `limit`, `offset`),
`InsertBuilder` (multi-row `row`/`values`, `returning`),
`UpdateBuilder` (`set`, the same condition helpers, `returning`,
`unfiltered`), and `DeleteBuilder` (same conditions, `returning`,
`unfiltered`) all compile to dialect-correct placeholders. An
empty `where_in` matches nothing (`1 = 0`).

Dialect rules enforced at build time:

- `RETURNING` on MySQL, SQL Server, or ClickHouse fails with
  `UnsupportedDialect` (see `Dialect.supports_returning`).
- `LIMIT`/`OFFSET` render dialect-correctly: PostgreSQL
  verbatim; SQLite/D1/libSQL offset-only as `LIMIT -1 OFFSET n`;
  MySQL/ClickHouse offset-only with the maximal `LIMIT`; SQL
  Server has no `LIMIT`, so windows render as
  `OFFSET m ROWS [FETCH NEXT n ROWS ONLY]` with
  `ORDER BY (SELECT NULL)` synthesized when the builder has no
  `ORDER BY`.
- `UPDATE`/`DELETE` with no `WHERE` clause fail to build unless
  the caller opts in explicitly with `.unfiltered()`. Assigning
  the same column twice in `SET` also fails to build. (Filtered
  ClickHouse lightweight `UPDATE`/`DELETE` remain valid and are
  what the ClickHouse provider's helpers build.)

## Schema builder

```blood
let users = neotales.db.TableBuilder.new("users")
    .id()
    .string("email").unique().not_null()
    .integer("org_id").references("orgs").on_delete(.Cascade)
    .boolean("active").default_val(neotales.db.Value.bool(true))
    .check_sql(neotales.db.DialectSql.new().default("org_id > 0"))
let plan = neotales.db.SchemaBuilder.new()
    .create_table(move users)
    .create_index("idx_users_org", "users", ["org_id"])
    .partial_unique_index("uq_users_email", "users", ["email"],
        neotales.db.DialectSql.new().default("deleted_at IS NULL"))
    .build()
let script = plan.to_script(neotales.db.Dialect.Sqlite)?
```

Column kinds: `id`, `integer`, `bigint`, `text`, `string`,
`boolean`, `real`, `blob`, `timestamp`, `fixed_binary(len)`
(`FixedString(len)` on ClickHouse), `var_binary(len)`,
`varchar(len)`; modifiers `not_null`, `unique`, `default_val`,
`references[_col]`, `on_delete` (`Restrict`/`Cascade`/`SetNull`)
apply to the most recent column. Calling a modifier before any
column exists, or `on_delete` without a reference, fails at
render with `Schema` (the fluent builders are infallible, so the
misuse is recorded and reported by `to_script`). Duplicate
column names are detected case-insensitively.
`alter_table_add_column` requires a one-column builder naming
the same table, with no table-level checks. Raw `check_sql`
expressions and partial-index `WHERE` clauses pass a lexical
preflight (`;`, comments, control characters, and unbalanced
parentheses/quotes outside quoted text are rejected).
`SchemaPlan.to_script(dialect)` fails on column-less tables,
duplicate columns, empty identifiers, and misuse.
`SchemaBuilder.finish(move b)` consumes the builder;
`build(b)` borrows it for reuse. Partial unique indexes render
for SQLite/D1/libSQL, PostgreSQL, and SQL Server (filtered
index); MySQL and ClickHouse fail with `UnsupportedDialect`.

## Migrations

```blood
let migration = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_users",
    up_sql: "CREATE TABLE users (id INTEGER);",
    down_sql: "DROP TABLE users;",
})
let checksum = migration.checksum()  // SHA-256 hex (format v2)
let runner = neotales.db.MigrationRunner.new(.Sqlite)
let applied = runner.apply_all([migration])?      // needs { neotales.db.Db }
let rolled_back = runner.rollback([migration], 1u64)?
```

`MigrationRunner` creates the ledger table, detects SHA-256
checksum drift and applied-but-missing migrations, applies
pending `up` scripts in version order, and rolls back the most
recent `down` scripts. `MigrationPlan` holds the pure planning
logic (`statuses`, `pending`, `validate`) for tests that never
touch a database. Checksums are domain-separated and
length-framed (`neotales-migration-v2` /
`neotales-dialect-migration-v2`): field boundaries cannot
collide. **Format v2 note:** ledgers written by the previous
newline-joined checksum format will read as drifted — migrate
existing databases together with the code upgrade.

Safety rules enforced by the runners:

- Every apply/rollback path (`apply_all`, `rollback`,
  `apply_modules`, `rollback_module`) runs under the dialect
  migration lock where one exists (PostgreSQL/Mysql/SQL Server),
  released on success and failure. MySQL `GET_LOCK` results
  (`0`/`NULL`) and SQL Server `sp_getapplock` failures fail the
  run instead of silently proceeding lock-free.
- `applied_order` continues from the maximum recorded sequence,
  and negative or out-of-range stored values fail closed —
  a non-tail rollback can no longer collide with a remaining
  record's order.
- `rollback` pre-validates every target (blank `down_sql`
  fails; nothing is silently deleted), and honors
  `allow_missing` for unrelated applied-but-absent records.
  `rollback_module` additionally rejects checksum drift on its
  targets and maintains the `{ledger}_modules`/`{ledger}_meta`
  aux tables when `module_ledger` is on.
- DDL plus ledger writes are separate `Db.execute` calls (no
  cross-dialect transaction is assumed), so treat a mid-run
  failure as "unknown — inspect and reconcile" on dialects
  without transactional DDL.

### Configuration, dialect SQL, and modules

- **`MigrationConfig`** — `ledger` (default
  `_neotales_migrations`), optional `schema` (qualifies ledger
  and aux tables, and is part of the lock key),
  `module_ledger`, `lock_timeout_ms` (default 10000),
  `allow_missing`. Fluent `with_*` setters plus `validate()`;
  `MigrationRunner.with_config`. `migration_lock_sql` /
  `migration_unlock_sql` are fallible and validate the config
  (overflow-safe timeout math; MSSQL timeouts must fit `i32`).
- **`DialectSql`** — per-dialect branches (`sqlite_family`,
  `sqlite`, `libsql`, `d1`, `postgres`, `mysql`, `mssql`,
  `clickhouse`, `default`/`default_sql`) resolved by
  `resolve(dialect)`.
- **`DialectMigration`** / **`MigrationModule`** — dialect-aware
  migrations bundled per module, with `irreversible` support.
  `MigrationRunner.plan` (dry-run), `apply_modules`, and
  `rollback_module` work over modules and return/consume a
  `MigrationReport` (`pending`/`applied`/`drifted`/`missing`/
  `skipped`/`irreversible`).
- **`split_mssql_batches(sql)`** — fallible lexer-based SQL
  Server `GO` splitter: `GO` is recognized only outside strings,
  quoted/bracketed identifiers, and nested block comments;
  trailing `--` comments, LF/CR/CRLF, `GO n` rejection, SQLCMD
  directive rejection, NUL rejection, and unterminated-token
  rejection all fail closed with `Migration`.
- **`is_missing_table_error(err, table)`** — tight classifier
  used to read a missing ledger as empty: the table name must
  appear as a whole (anchored) identifier, except for the
  providers' redacted `mysql error 1146` / `sql server error
  208` codes, which carry no name to match.
- **`Seeder` / `run_seeders`** — idempotent dialect SQL scripts
  executed verbatim (SQL Server `GO` batches split), stopping
  at the first failure.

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

## Transactions

`TxDb` adds linear `DbTx` handles to the same operations:
`begin(iso)` returns a handle consumed exactly once by `commit`
or `rollback`. `IsolationLevel` (`ReadCommitted`,
`RepeatableRead`, `Serializable`, `Immediate`) renders via
`begin_sql(dialect)` — PostgreSQL/MySQL name the level, the
SQLite family maps `Immediate`/`Serializable` to
`BEGIN IMMEDIATE`, and SQL Server emits
`SET TRANSACTION ISOLATION LEVEL …; BEGIN TRANSACTION`.
`TxDb.execute`/`query` take no handle, so single-connection
providers serialize the transaction on their connection;
`begin` before executing and consume the handle exactly once.
`execute_batch` runs compiled statements in order on `Db`.

## Tests

```sh
blood test lib/db/api
blood check lib/db/api
blood lint lib/db/api/
```
