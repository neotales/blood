# neotales.db.sqlite

SQLite support for `neotales.db`, backed by Blood's first-party
pure-Blood SQLite 3 engine, `bsqlite` (v0.0.19): real `.db` files,
`:memory:` databases, WAL, transactions, and typed `?` parameter
binding. No FFI and no C SQLite.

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
`sqlite:app.db?mode=wal`, `sqlite:app.db?mode=ro` (read-only),
`sqlite://:memory:`, `sqlite::memory:`, `:memory:`, or a bare
path. `SqliteUrl.parse(url)?.config()` builds the matching
`SqliteConfig`. `migration_table_sql()` returns the
`_neotales_migrations` DDL for SQLite.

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
transaction is open (or one already is).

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
database with an explicit config. A read-only in-memory config is
accepted but has nothing to refuse writes on — the file-backed
read-only path is the meaningful one.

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
layer.)

Per the `Db` service contract, `execute` discards `RETURNING`
rows; use `query` to keep them.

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

> **Windows note:** upstream `bsqlite` v0.0.19 does not yet support
> concurrent non-exclusive WAL snapshots on Windows (`snapshot_guard`
> returns `Busy`), so on Windows keep `max_size == 1` for file-backed
> pools until upstream `bsqlite` adds Windows SHM locking.

## Tests

```sh
blood test lib/db/sqlite
```

Covers `:memory:` CRUD, typed `Value` round-trips
(`Null`/`Bool`/`Int`/`Float`/`Text`/`Blob`), parameterized
queries (including an SQL-injection payload stored literally),
joins, `GROUP BY` aggregates, transactions, foreign keys,
migrations through the service layer, typed error recovery, and
file-backed durability: write to a `TempDir` file, close, reopen,
and assert the rows persisted in WAL mode — plus read-only
refusal of writes.
