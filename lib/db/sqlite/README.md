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
Grant { via: ["neotales.db.sqlite", "bsqlite"], caps: [.Clock, .Fs, .Stdio] }
```

The `bsqlite` dependency declares caps `[.Clock, .Fs, .Stdio]`. `WITH RECURSIVE` and `CREATE TEMP TABLE` are upstream `bsqlite` SQLite-subset limitations, not `neotales.db.sqlite` limitations. `SqliteConnection` wraps one connection, used from one place at a time. Values bind as typed parameters and never interpolate into SQL text.

## What you can do

**Build a config and read its pragmas.** ⚙️ `pragma_statements` returns the statements a connection applies on open.

```blood
let cfg = neotales.db.sqlite.SqliteConfig.new("app.db")
    .with_journal_mode(neotales.db.sqlite.JournalMode.Wal)
    .with_foreign_keys(true)
    .with_busy_timeout(2500u64)
let pragmas = neotales.db.sqlite.pragma_statements(cfg.clone())
```

**Open a file database and run parameterized statements.** 💾 Writes with `RETURNING` return rows through `query_params`.

```blood
provide { std.sys.Host } {
    let conn = neotales.db.sqlite.SqliteConnection.open_file("app.db")?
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
    assert rows[0].clone().get_str("email")? == "a@x.io"
}
```

**Open an in-memory database.** 🧠 Use `open_memory()` for tests and short-lived stores.

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed } {
    let conn = neotales.db.sqlite.SqliteConnection.open_memory()?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)
    conn.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT)")?
    conn.execute_params("INSERT INTO t (v) VALUES (?)", [neotales.db.Value.text("hi")])?
    let rows = conn.query("SELECT v FROM t")?
}
```

**Provide SQLite as the `Db` service.** 🔌 `SqliteDb` adapts one connection to `neotales.db.Db`. A `:memory:` pool stays capped at one connection.

```blood
provide { std.sys.MemFs, std.sys.Clock.Fixed, neotales.db.sqlite.SqliteDb(neotales.db.sqlite.SqliteConfig.in_memory()) } {
    neotales.db.Db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT)", [])?
    let rows = neotales.db.Db.query("SELECT v FROM t", [])?
}
```

## Licence

[MIT](../../../LICENSE.md)
