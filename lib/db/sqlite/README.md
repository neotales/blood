# neotales.db.sqlite

SQLite support for the unified `neotales.db.Db` service, backed by the pure Blood `bsqlite` engine with files, in-memory databases, WAL, and transactions.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/sqlite --name neotales.db.sqlite
```

In the consuming project's root `workspace.blood`, grant the `bsqlite` dependency:

```blood
Grant { source: .Blood, via: ["neotales.db.sqlite", "bsqlite"], caps: [.Clock, .Fs, .Random, .Stdio] }
```

The `bsqlite` dependency declares caps `[.Clock, .Fs, .Random, .Stdio]` (the `.Random` cap seeds per-connection SQL `random()`/`randomblob()`; unseeded calls fail with `bsqlite.Error.UnseededRandom`, mapped to `neotales.db.DbError.Query`). `WITH RECURSIVE` and `CREATE TEMP TABLE` are upstream `bsqlite` SQLite-subset limitations, not `neotales.db.sqlite` limitations. `SqliteConnection` wraps one connection, used from one place at a time. Values bind as typed parameters and never interpolate into SQL text.

## What you can do

**Build a config and read its pragmas.** ⚙️ `SqliteConfig.new(path)` defaults to WAL journaling, foreign keys on, and a 5 second busy timeout. `pragma_statements` returns the statements a connection applies on open. `JournalMode` variants are `Delete`, `Wal`, and `Memory` (memory is valid only for `:memory:` configs).

```blood
let cfg = neotales.db.sqlite.SqliteConfig.new("app.db")
    .with_journal_mode(neotales.db.sqlite.JournalMode.Wal)
    .with_foreign_keys(true)
    .with_busy_timeout(2500u64)
let pragmas = neotales.db.sqlite.pragma_statements(cfg.clone())
```

**Open a file database and run parameterized statements.** 💾 Writes with `RETURNING` return rows through `query_params`. Placeholders are `?`.

```blood
provide { std.sys.Host } {
    var conn = neotales.db.sqlite.SqliteConnection.open_file("app.db")?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)

    conn.execute("CREATE TABLE \"users\" (\"id\" INTEGER PRIMARY KEY, \"email\" TEXT UNIQUE)")?
    let changed = conn.execute_params(
        "INSERT INTO \"users\" (\"email\") VALUES (?)",
        [neotales.db.Value.text("a@x.io")],
    )?

    conn.begin()?
    conn.execute_params("INSERT INTO \"users\" (\"email\") VALUES (?)", [neotales.db.Value.text("b@x.io")])?
    conn.commit()?

    let rows = conn.query_params(
        "SELECT \"id\", \"email\" FROM \"users\" WHERE \"email\" = ?",
        [neotales.db.Value.text("a@x.io")],
    )?
    assert rows[0u64].clone().get_str("email")? == "a@x.io"
}
```

**Open an in-memory database.** 🧠 Use `open_memory()` for tests and short-lived stores. Each in-memory connection is a private volume.

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed } {
    var conn = neotales.db.sqlite.SqliteConnection.open_memory()?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)
    conn.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT)")?
    conn.execute_params("INSERT INTO t (v) VALUES (?)", [neotales.db.Value.text("hi")])?
    let rows = conn.query("SELECT v FROM t")?
}
```

**Provide SQLite as the `Db` service.** 🔌 `SqliteDb` adapts one connection to `neotales.db.Db`. A `:memory:` pool stays capped at one connection, because each memory connection is a separate private database.

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed, neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()) } {
    neotales.db.Db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT)", [])?
    let rows = neotales.db.Db.query("SELECT v FROM t", [])?
}
```

**Pool file connections and use savepoints.** 🏊 `SqlitePool` reuses verified idle connections and rolls back leftovers on release. Connections also expose `savepoint`, `rollback_to_savepoint`, and `release_savepoint` inside a transaction.

```blood
provide { std.sys.Host } {
    let pool = neotales.db.sqlite.SqlitePool.new(
        neotales.db.sqlite.SqlitePoolConfig.new(
            neotales.db.sqlite.SqliteConfig.new("app.db")).with_max_size(2u64))?
    defer neotales.db.sqlite.SqlitePool.close_all(move pool)
    var conn = pool.acquire()?
    conn.begin()?
    conn.savepoint("sp1")?
    conn.execute_params("INSERT INTO t (v) VALUES (?)", [neotales.db.Value.text("x")])?
    conn.rollback_to_savepoint("sp1")?
    conn.commit()?
    pool.release(move conn)
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
