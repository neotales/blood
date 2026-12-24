# neotales.db.sqlite

SQLite support for `neotales.db`, backed by Blood's first-party
pure-Blood SQLite 3 engine, `bsqlite` (v0.0.19): real `.db` files,
`:memory:` databases, WAL, transactions, and typed `?`/`?NNN`
parameter binding. No FFI and no C SQLite.

> **Scope:** `SqliteConnection` wraps one linear `bsqlite.Database`:
> one connection, used from one place at a time (or through the
> single-connection `SqliteDb` layer below). `SqlitePool` below
> pools such connections; a `:memory:` pool is capped at one
> connection. Values are bound as typed parameters, never
> interpolated into SQL text. Booleans bind as SQLite integers
> `1`/`0` and read back as `Int(1)`/`Int(0)`.

## Install

```blood
Package {
    name: "neotales.db.sqlite"
    deps: [
        Dep { name: "neotales.db" }
        Dep { name: "bsqlite", source: .Blood, caps: [.Clock, .Fs, .Stdio] }
    ]
}
```

This package itself uses no stdio; the `.Stdio` cap on the
`bsqlite` edge is retained because `bsqlite`'s own package edge
requires it (dropping it fails lock verification), not because
any call here performs I/O on stdio.

## Configuration

```blood
let cfg = neotales.db.sqlite.SqliteConfig.new("app.db")
    .with_journal_mode(neotales.db.sqlite.JournalMode.Wal)
    .with_foreign_keys(true)
    .with_busy_timeout(2500u64)
let pragmas = neotales.db.sqlite.pragma_statements(cfg.clone())
// ["PRAGMA journal_mode = WAL;", "PRAGMA foreign_keys = ON;", ...]
```

`SqliteConfig.validate()` (run by every open and by
`SqlitePool.new`) fails fast with `InvalidConfig` when the path
is empty, contains NUL or ASCII control characters, is a `file:`
URI or any other scheme URL, ends in a path separator, or when
`busy_timeout_ms` is outside `1..=2147483647`. `JournalMode.Memory`
is valid only for `:memory:` configs — `bsqlite` accepts just
`WAL`/`DELETE` on files — so `validate` rejects it on file
configs and `pragma_statements` never emits
`PRAGMA journal_mode = MEMORY` (the journal statement is omitted
entirely for `:memory:` configs, where `bsqlite` ignores it).

`describe()` and `describe_redacted()` are log-safe: file paths
are never echoed (only their length, in `describe_redacted`), so
a misconfigured secret-bearing URL cannot leak into logs.

URLs are parsed fail-closed by `SqliteUrl.parse(url)?.config()`:

- `sqlite:///abs/path.db`, `sqlite:relative/path.db?mode=wal`
- `sqlite:app.db?mode=ro` (read-only; `mode` keys and values are
  case-insensitive — `RO`, `Ro`, `WAL` all work)
- `sqlite::memory:`, `sqlite://:memory:`, `:memory:`
- a bare path such as `app.db` (a file literally named `memory`
  stays a file named `memory`; only `:memory:` is in-memory)

Accepted `mode=` values are `ro`, `rw`, `rwc`, `wal`, `delete`,
`rollback`, and `memory` (the last only on a `:memory:` path).
Anything else is rejected with `InvalidConfig` rather than
silently dropped: unknown or duplicate query parameters, unknown
`mode=` values, `#` fragments, `file:` URIs, non-`sqlite:`
schemes, and non-empty `sqlite://` hosts
(`sqlite://localhost/var/app.db`). `migration_table_sql()`
returns the `_neotales_migrations` DDL for SQLite.

## Connections

`SqliteConnection` is linear (it owns `bsqlite.Database`): borrow
it mutably for operations and consume it exactly once with
`close(move conn)`. Every operation needs `std.sys.Fs` and
`std.sys.Clock` (the connection clock is stamped from the host
clock before each statement) and fails with `neotales.db.DbError`.

```blood
provide { std.sys.Host } {
    // File-backed: opens (or creates) app.db read-write, applies
    // journal_mode = WAL, foreign_keys = ON, busy_timeout = 5000.
    let conn = neotales.db.sqlite.SqliteConnection.open_file("app.db")?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)

    conn.execute("CREATE TABLE \"users\" (\"id\" INTEGER PRIMARY KEY, \"email\" TEXT UNIQUE)")?
    let changed = conn.execute_params(
        "INSERT INTO \"users\" (\"email\") VALUES (?)",
        [neotales.db.Value.text("a@x.io")],
    )?  // changed == 1

    conn.begin()?
    conn.execute_params("INSERT INTO \"users\" (\"email\") VALUES (?)", [neotales.db.Value.text("b@x.io")])?
    conn.commit()?

    let rows = conn.query_params(
        "SELECT \"id\", \"email\" FROM \"users\" WHERE \"email\" = ?",
        [neotales.db.Value.text("a@x.io")],
    )?
    assert rows[0].clone().get_str("email")? == "a@x.io"

    // Writes with RETURNING return their rows through query_params.
    let inserted = conn.query_params(
        "INSERT INTO \"users\" (\"email\") VALUES (?) RETURNING \"id\"",
        [neotales.db.Value.text("c@x.io")],
    )?
}
```

Committed rows are durable: closing and reopening the same file
with `open_file` (or `SqliteConnection.open(config)`) sees them.
`SqliteConfig.new(path).with_read_only(true)` opens the existing
file through `bsqlite`'s reader instead — reads work and writes
fail with `DbError.Query`.

`execute`/`execute_script` take multi-statement scripts when
unparameterized; `execute_params` and `query_params` take exactly
one statement with `?` placeholders. `begin`/`commit`/`rollback`
map to `BEGIN`/`COMMIT`/`ROLLBACK` and fail with `Query` when no
transaction is open (or one already is); `begin_immediate()` is
`BEGIN IMMEDIATE`. `savepoint(name)`, `release_savepoint(name)`,
and `rollback_to_savepoint(name)` wrap SQLite savepoints (the
name is quoted as an identifier). `is_poisoned()`,
`is_in_transaction()`, `changes()`, `total_changes()`, and
`last_insert_rowid()` expose connection metadata.

Errors keep their fidelity: constraint failures carry the
sub-kind in the message (`"constraint failed: unique"`,
`"constraint failed: foreign_key"`, `"not_null"`, …) via
`bsqlite.Database.last_constraint_kind()`; lock contention
(`.Busy`) surfaces as `Connection` with message
`"database is locked (busy; retryable)"`, distinct from
corruption (`Connection`, `"… (corrupt database; not retryable)"`);
and `.Unsupported` maps to `UnsupportedDialect`.

### Keyed opens (HashDoS protection)

The plain `open*` constructors use `bsqlite`'s all-zero SipHash
key, which leaves hash-based query operators (`GROUP BY`,
`DISTINCT`, hash joins) over attacker-controlled rows exposed to
algorithmic-complexity denial of service. When a connection will
query untrusted data, open it keyed instead — the key is supplied
by the caller, so `open` callers keep their `{ Fs, Clock }`
effect set:

```blood
provide { std.sys.Host, std.sys.Random.Live } {
    let key = std.crypto.SipKey.random()?
    let conn = neotales.db.sqlite.SqliteConnection.open_with_key(
        neotales.db.sqlite.SqliteConfig.new("app.db"), key)?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)
    // …also: open_memory_with_key(key), open_file_with_key(path, key),
    // config.with_hash_key(key), SqlitePoolConfig.with_hash_key(key),
    // and the SqliteDbWithKey(config, key) layer below.
}
```

### In-memory

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed } {
    let conn = neotales.db.sqlite.SqliteConnection.open_memory()?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)
    conn.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT)")?
    conn.execute_params("INSERT INTO t (v) VALUES (?)", [neotales.db.Value.text("hi")])?
    let rows = conn.query("SELECT v FROM t")?
}
```

`SqliteConnection.open(SqliteConfig.in_memory())` is the same
database with an explicit config. A read-only `:memory:` config
is accepted: it opens a private volume through `bsqlite`'s
read-write constructor, but this wrapper refuses writes on it —
`execute`/`execute_script` fail immediately, and `query` refuses
every mutating statement (DML behind comments or `WITH …` CTEs,
DDL, `PRAGMA` setters, transaction control) before the engine
sees it, while reads such as `SELECT` and `PRAGMA journal_mode`
work. The file-backed read-only path remains the meaningful one
for real data; a read-only `:memory:` database starts empty and
can never gain rows.

### The `Db` service layer

Provide `SqliteDb(config)` as the `neotales.db.Db` layer for the
migration runner and compiled builders. It checks its single
connection out per statement and returns it even on failure, and
closes it when the `provide` block exits:

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed, neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()) } {
    neotales.db.Db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY)", [])?
    let runner = neotales.db.MigrationRunner.new(neotales.db.Dialect.Sqlite)
    let n = runner.apply_all([migration])?
}
```

(Swap `SqliteConfig.in_memory()` for `SqliteConfig.new("app.db")`
and `std.sys.Host` for `MemFs`/`Clock.Fixed` for a file-backed
layer. `SqliteDbWithKey(config, key)` is the keyed variant.)

Per the `Db` service contract, `execute` discards `RETURNING`
rows; use `query` to keep them. On the return path the layer
rolls back a leftover transaction and restores drifted
`foreign_keys`/`busy_timeout` pragmas; a poisoned connection is
never silently recycled — a file-backed layer reopens the same
file when possible, while a `:memory:` layer parks the poisoned
handle so later statements fail explicitly instead of silently
seeing a fresh empty database.

## Connection pool

A bounded, single-owner, linear pool of `SqliteConnection`s.
`close_all` consumes the pool, mirroring
`SqliteConnection.close(move conn)`:

```blood
provide { std.sys.Host } {
    let pool = neotales.db.sqlite.SqlitePool.new(
        neotales.db.sqlite.SqlitePoolConfig.new(
            neotales.db.sqlite.SqliteConfig.new("app.db")).with_max_size(2u64))?
    defer neotales.db.sqlite.SqlitePool.close_all(move pool)

    let conn = pool.acquire()?
    conn.execute("CREATE TABLE IF NOT EXISTS \"items\" (\"id\" INTEGER PRIMARY KEY, \"name\" TEXT)")?
    pool.release(move conn)
    // A later acquire() reuses the idle connection.
}
```

Defaults: `max_size` 4 for file-backed paths. At capacity,
`acquire` fails with `DbError.Connection("pool exhausted")`
instead of blocking. A `:memory:` pool is capped at
`max_size` 1 (`SqlitePoolConfig.new` defaults it to 1, and a
larger value fails with `InvalidConfig`): every `:memory:` open
is a private, isolated empty database, so a second pooled
connection could not see the first one's tables. Reuse of the
single connection is what preserves a `:memory:` pool's tables
across acquire/release; file-backed `.db` paths pool up to
`max_size` WAL connections against the same file safely.

Caveats for file-backed pools:

- Use WAL for `max_size > 1`. `JournalMode.Delete` holds an
  exclusive writer lease in `bsqlite`, so concurrent pooled
  connections against a DELETE-mode file contend for locks
  (`Busy` → retryable `Connection` errors).
- Initialize a brand-new database file (create its schema)
  before acquiring a second concurrent connection to it: a
  second handle opening a still-0-byte file before the first
  handle has written can race the initial publication.

Return-path hygiene: `release` rolls back a leftover open
transaction, restores drifted `foreign_keys`/`busy_timeout`
pragmas, and quarantines poisoned connections instead of pooling
them. Foreign handles (connections not opened by this pool —
each pooled connection carries the pool's provenance tag — or
any connection released while nothing is checked out) are closed
without touching the in-use count. Retire a checked-out
connection you do not want reused with `discard` rather than
`SqliteConnection.close`, which would leak its in-use slot.
Discarding (or quarantining) the sole `:memory:` connection
marks the pool dead (`is_dead()`): `acquire` then fails
explicitly instead of silently handing out a fresh empty
database. Create a new pool to start over.

> **Windows note:** upstream `bsqlite` v0.0.19 does not yet support
> concurrent non-exclusive WAL snapshots on Windows (`snapshot_guard`
> returns `Busy`), so on Windows keep `max_size == 1` for file-backed
> pools until upstream `bsqlite` adds Windows SHM locking.

Known upstream limits inherited from `bsqlite` v0.0.19:
`WITH … INSERT/UPDATE/DELETE` is rejected (`Unsupported` →
`UnsupportedDialect`) on the RETURNING and exec paths — use
plain `INSERT … SELECT` for writes and `WITH … SELECT` for
queries — and `PRAGMA synchronous` is not configurable through
this package (engine defaults apply).

## Tests

```sh
blood test lib/db/sqlite
```

Covers `:memory:` CRUD, typed `Value` round-trips
(`Null`/`Bool`/`Int`/`Float`/`Text`/`Blob`), parameterized
queries (including an SQL-injection payload stored literally and
`?NNN` indexed binding), joins, `GROUP BY` aggregates,
transactions and savepoints, foreign keys, migrations through
the service layer, typed error recovery (including constraint
sub-kinds), keyed (`SipKey`) opens for memory/file/pool/layer,
file-backed durability across reopen, read-only refusal of
writes (file and `:memory:`, including commented, `WITH …`,
DDL, and `PRAGMA`-setter statements), fail-closed URL parsing
and config validation, redacted descriptions, pool hygiene
(validation at construction, transaction rollback and pragma
restore on release, foreign-handle refusal, `discard` semantics,
`:memory:` loss made explicit), and pool exhaustion.
