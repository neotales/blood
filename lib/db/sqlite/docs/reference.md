# neotales.db.sqlite reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Engine and configuration

The engine is `bsqlite`, a pure Blood SQLite implementation pulled in as a `.Blood` source dependency with caps `[.Clock, .Fs, .Stdio]`. The consuming project must grant those caps in its root `workspace.blood` (see the README). `SqliteConnection` is linear and wraps one connection used from one place at a time; `close(move conn)` consumes it exactly once.

`SqliteConfig` fields: `path`, `journal_mode`, `foreign_keys`, `busy_timeout_ms`, `read_only`, and `hash_key` (an `Option<std.crypto.SipKey>`). Defaults from `SqliteConfig.new(path)`: WAL, foreign keys on, 5000 ms busy timeout. `SqliteConfig.in_memory()`: path `:memory:`, `JournalMode.Memory`, foreign keys on, 5000 ms.

`JournalMode` variants and the `bsqlite` reality behind them:

| Mode | `name()` | Behavior |
| --- | --- | --- |
| `Delete` | `DELETE` | Rollback journal, the SQLite default |
| `Wal` | `WAL` | Write-ahead log, accepted on file databases |
| `Memory` | `MEMORY` | Valid only for `:memory:` configs; `validate` rejects it on files and `pragma_statements` never emits it |

`pragma_statements(config)` returns the journal mode, foreign keys, and busy timeout statements a connection applies on open; `pragma_sql(config)` joins them into one script. `describe` and `describe_redacted` render the config (the redacted form is safe for attacker-influenced logs). `migration_table_sql()` returns the SQLite ledger DDL.

## Types and parameters

Parameters bind as typed `neotales.db.Value`s against `?` placeholders and are never interpolated into SQL text. The value set is `Null`, `Bool`, `Int(i64)`, `Float(f64)`, `Text`, and `Blob`, matching SQLite storage classes. `execute_params` returns the affected row count; writes that produce rows (`RETURNING`) return them through `query_params`. `changes()` and `total_changes()` report affected rows for the last statement and the connection lifetime, and `last_insert_rowid()` reports the rowid of the last insert.

Connection accessors: `config`, `is_in_transaction`, `is_poisoned`, `is_read_only`. Transaction methods: `begin`, `begin_immediate`, `commit`, `rollback`, `savepoint(name)`, `rollback_to_savepoint(name)`, `release_savepoint(name)`.

## Layers and pool

| Item | Shape |
| --- | --- |
| `SqliteDb` layer | `neotales.db.Db` over one connection; needs `std.sys.Fs` and `std.sys.Clock` |
| `SqliteDbWithKey` layer | Same, with a `std.crypto.SipKey` for the keyed engine |
| `SqlitePool` | Linear pool; `acquire`, `release`, `discard`, `close_all`, `idle_count`, `in_use_count`, `max_size`, `is_dead`, `config` |
| `SqlitePoolConfig` | `new(cfg)`, `with_max_size(n)`, `with_hash_key(key)` |

There is no `TxDb` layer in this package: drive transactions on the connection (`begin`, `commit`, `savepoint` and friends) or through the pool, not through `neotales.db.TxDb`.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Storage | File databases, private `:memory:` databases, WAL and DELETE journal modes, read-only file configs | `file:` URIs (use a plain path or a `sqlite:` URL via `SqliteUrl.parse`), `MEMORY` journal mode on files, shared-memory databases |
| Queries | Parameterized `?` binding, `RETURNING` through `query_params`, multi-statement `execute_script`, savepoints | `WITH RECURSIVE` and `CREATE TEMP TABLE`, which are upstream `bsqlite` SQLite-subset limitations |
| Transactions | `BEGIN`, `BEGIN IMMEDIATE`, commit, rollback, savepoints on the connection | A `TxDb` service layer |
| Concurrency | One connection at a time per handle; pooled file connections with rollback-on-release quarantine | A `:memory:` pool above one connection (each memory connection is a private database) |
| Keys | Optional SipHash key for keyed hash tables, per config, per open, or per pool | SQLCipher-style encrypted database files (the key here is a hash key, not a file encryption key) |
