# neotales.db reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Values and rows

`Value` is the closed set every dialect round-trips: `Null`, `Bool(bool)`, `Int(i64)`, `Float(f64)`, `Text(str)`, and `Blob(Vec<u8>)`. The `Null` variant is used directly; helpers are `Value.bool`, `Value.int`, `Value.float`, `Value.text`, and `Value.blob`, plus `is_null`, `type_name`, `to_literal(dialect)`, and `describe_redacted`. `to_literal` exists for the few places SQL text must embed a literal; binding parameters is preferred because literals are dialect-specific (a blob renders as `X'...'` for SQLite and MySQL, `0x...` for SQL Server).

`QueryResult` carries `rows: Vec<Row>` and `rows_affected: u64`. `QueryResult.from_rows(rows)` sets the affected count to the row count; `QueryResult.affected(n)` builds a write result; `QueryResult.empty()` builds an empty one. `execute` discards `RETURNING` rows unless the caller uses `query`, so read writes that return rows through `query`.

## Dialects

| Dialect | `name()` | Aliases in `from_name` | Placeholder | Identifier quoting | `RETURNING` |
| --- | --- | --- | --- | --- | --- |
| `Sqlite` | `sqlite` | `sqlite` | `?` | `"ident"` | yes |
| `Postgres` | `postgres` | `postgres`, `postgresql`, `pg` | `$1`, `$2`, ... | `"ident"` | yes |
| `Mysql` | `mysql` | `mysql`, `mariadb` | `?` | `` `ident` `` | no |
| `Mssql` | `mssql` | `mssql`, `sqlserver`, `sql_server` | `@p1`, `@p2`, ... | `[ident]` | no |
| `D1` | `d1` | `d1`, `cloudflare_d1` | `?` | `"ident"` | yes |
| `Libsql` | `libsql` | `libsql`, `turso`, `libturso` | `?` | `"ident"` | yes |
| `Clickhouse` | `clickhouse` | `clickhouse`, `ch` | `?` | `` `ident` `` | no |

`Dialect.quote_ident` rejects empty identifiers, identifiers over 128 bytes, and identifiers containing ASCII control characters, and never echoes the identifier into the error message. ClickHouse is the odd case: the `neotales.clickhouse` provider rewrites each `?` to a typed `{pN:Type}` parameter at bind time.

## Services

- `Db` service: `dialect()`, `execute(sql, params)`, `query(sql, params)`, plus the free helpers `dialect()`, `execute`, `query`, `execute_compiled`, and `query_compiled`. Layers: `Db.Memory(state)`.
- `TxDb` service: the `Db` operations plus `begin(iso)`, `commit(move tx)`, and `rollback(move tx)`. Layers: `TxDb.Memory(state)`, whose `begin` always returns handle id 1 and tracks no real transaction state.
- `MemoryState.new(dialect, rows)` and `MemoryState.affected(dialect, rows_affected)` build the canned state for the memory layers.
- `DbTx` is linear: `DbTx.new(id, dialect, isolation)`, accessors `id`, `dialect`, `isolation`, and `into_parts` for provider layers.

`IsolationLevel` variants: `ReadCommitted`, `RepeatableRead`, `Serializable`, `Immediate`. `IsolationLevel.begin_sql(level, dialect)` renders the per-dialect begin statement: PostgreSQL `BEGIN ISOLATION LEVEL ...` (with `Immediate` degrading to `READ COMMITTED`), SQLite family `BEGIN` or `BEGIN IMMEDIATE`, MySQL `START TRANSACTION ISOLATION LEVEL ...`, SQL Server `SET TRANSACTION ISOLATION LEVEL ...; BEGIN TRANSACTION`, and ClickHouse plain `BEGIN`. The helper only renders text; a provider that cannot honor a level on ClickHouse should fail `begin` itself.

Transaction support is per provider, not universal: `neotales.db.postgres` provides a real `PgTxDb` layer, while the other providers in this batch expose transactions only through their own client types (or not at all). Check the provider reference before designing around `TxDb`.

## Migrations

`MIGRATION_TABLE` is `_neotales_migrations`. `migration_table_sql(dialect)` renders the ledger DDL per dialect. `MigrationRunner.new(dialect)` and `MigrationRunner.with_config(dialect, config)` build a runner; `MigrationConfig` options are `with_ledger`, `with_schema`, `with_module_ledger`, `with_allow_missing`, and `with_lock_timeout_ms`, with `meta_name` and `modules_name` derived from the config. `migration_lock_sql` and `migration_unlock_sql` render the per-dialect advisory lock statements (`None` on dialects without one).

`MigrationStatus` variants: `Pending`, `Applied`, `Drifted`, `Missing`, each with a `name()` string. `PlannedMigration` pairs a migration with its status. `AppliedMigration.new(version, name, checksum, sequence)` records one applied row.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Dialects | SQLite, PostgreSQL, MySQL and MariaDB (aliased to `Mysql`), SQL Server, D1, libSQL, ClickHouse | Any dialect beyond the seven `Dialect` variants |
| Values | `Null`, `Bool`, `Int(i64)`, `Float(f64)`, `Text`, `Blob` | Unsigned integers above `i64`, decimals as a distinct type, dates as a distinct type (carry them as text or int) |
| Query building | `select`, `insert_into`, `update`, `delete_from`, schema plans, compiled queries | Joins, subqueries, and aggregates in the fluent builders (write SQL text with parameters instead) |
| Transactions | `TxDb` service shape, `IsolationLevel.begin_sql` rendering, `DbTx` handle | A guarantee that every provider implements `TxDb` |
| Migrations | Apply, rollback, status, drift detection, per-dialect SQL, modules, seeders | A v1 checksum ledger (v2 checksums read as drifted against v1 ledgers) |
