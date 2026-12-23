# neotales.db.sqlite

SQLite support for `neotales.db`: configuration and URL parsing,
`PRAGMA` generation, and a deterministic pure-Blood in-memory
engine. Depends only on `neotales.db` (and Blood `std`) — no FFI,
no C SQLite, no external fetches.

> **Scope:** `SqliteMemory` is a test engine, not SQLite. It
> implements the statement shapes `neotales.db` emits (schema
> scripts, builders, migrations) with SQLite-dialect semantics
> for those shapes: `?` placeholders, quoted identifiers,
> `PRIMARY KEY`/`UNIQUE` enforcement, generated integer ids.
> There is no file format, locking, type affinity, or query
> planner. A file-backed engine is future work; `SqliteConfig`
> already carries everything it would need.

## Install

```blood
Package { name: "neotales.db.sqlite", deps: [Dep { name: "neotales.db" }] }
```

## Configuration

```blood
let cfg = neotales.db.sqlite.SqliteConfig.new("app.db")
    .with_journal_mode(neotales.db.sqlite.JournalMode.Wal)
    .with_foreign_keys(true)
    .with_busy_timeout(2500u64)
let pragmas = neotales.db.sqlite.pragma_statements(cfg.clone())
// ["PRAGMA journal_mode = WAL;", "PRAGMA foreign_keys = ON;", ...]
```

URLs: `sqlite://data/app.db`, `sqlite:///abs/path.db`,
`sqlite:app.db?mode=wal`, `sqlite://:memory:`, `sqlite::memory:`,
`:memory:`, or a bare path. `SqliteUrl.parse(url)?.config()`
builds the matching `SqliteConfig`.

## The in-memory engine

```blood
let e = neotales.db.sqlite.SqliteMemory.in_memory()
e.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, email TEXT UNIQUE)", [])?
e.execute("INSERT INTO t (email) VALUES (?)", [neotales.db.Value.text("a@x.io")])?
let rows = e.query("SELECT id, email FROM t WHERE email = ?", [neotales.db.Value.text("a@x.io")])?
```

Supported: `CREATE TABLE` (with `PRIMARY KEY`/`UNIQUE` column
flags and generated ids), `DROP TABLE [IF EXISTS]`, `CREATE
INDEX` (validated, then a no-op), `ALTER TABLE … ADD/DROP
COLUMN`, `PRAGMA` (no-op), multi-row `INSERT … VALUES …
[RETURNING]`, `SELECT` with `WHERE` (`=`, `<`, `>`, `<=`, `>=`,
`<>`, `IN`, `IS [NOT] NULL`), `ORDER BY`, `LIMIT`/`OFFSET`,
`UPDATE … SET … WHERE …`, `DELETE … WHERE …`. Values may be
placeholders (`?` or `$N`) or literals (numbers, `'text'` with
`''` escapes, `NULL`, `TRUE`/`FALSE`, `X'hex'` blobs).
Multi-statement scripts run in order; `rows_affected` sums.

Provide it as the `Db` service for migration-runner tests:

```blood
provide { neotales.db.sqlite.SqliteMemoryDb } {
    let runner = neotales.db.MigrationRunner.new(neotales.db.Dialect.Sqlite)
    let n = runner.apply_all([migration])?
}
```

`migration_table_sql()` returns the `_neotales_migrations` DDL
for SQLite.

## Tests

```sh
blood test lib/db/sqlite
```
