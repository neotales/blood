# neotales.db.sqlite recipes

Back to the [README](../README.md). See also the [reference](reference.md).

## Grant the engine dependency first

In the consuming project's root `workspace.blood`:

```blood
Grant { source: .Blood, via: ["neotales.db.sqlite", "bsqlite"], caps: [.Clock, .Fs, .Random, .Stdio] }
```

Without this grant the `bsqlite` dependency cannot run. The engine caps are `[.Clock, .Fs, .Random, .Stdio]`; the connection methods need `std.sys.Fs` and `std.sys.Clock` but never network access. SQL `random()`/`randomblob()` fail with `bsqlite.Error.UnseededRandom`, mapped to `neotales.db.DbError.Query`: `neotales.db.sqlite` currently does not expose a `seed_random` method on `SqliteConnection`, so there is no seeding call to make and those SQL functions always fail.

## Configure a database

```blood
let cfg = neotales.db.sqlite.SqliteConfig.new("app.db")
    .with_journal_mode(neotales.db.sqlite.JournalMode.Wal)
    .with_foreign_keys(true)
    .with_busy_timeout(2500u64)
    .with_read_only(false)
cfg.validate()?
let pragmas = neotales.db.sqlite.pragma_statements(cfg.clone())
```

`SqliteConfig.in_memory()` builds the `:memory:` config. `SqliteUrl.parse` accepts `sqlite:` URLs and bare paths, plus `:memory:`; it rejects `file:` URIs and every other scheme, and the only honoured query key is `mode=` with values `ro`, `rw`, `rwc`, `wal`, `delete`, or `memory`. Validation rejects empty paths, NUL and control characters in the path, paths ending in a separator, busy timeouts outside `1..=2147483647`, and `JournalMode.Memory` on a file config.

## Open and query directly

```blood
provide { std.sys.Host } {
    var conn = neotales.db.sqlite.SqliteConnection.open(cfg)?
    defer neotales.db.sqlite.SqliteConnection.close(move conn)

    conn.execute("CREATE TABLE IF NOT EXISTS users (id INTEGER PRIMARY KEY, email TEXT UNIQUE)")?
    let inserted = conn.query_params(
        "INSERT INTO users (email) VALUES (?) RETURNING id, email",
        [neotales.db.Value.text("a@x.io")],
    )?
    assert inserted[0u64].clone().get_i64("id")? == 1i64

    assert conn.last_insert_rowid() == 1i64
    assert conn.changes() == 1i64
    assert !conn.is_in_transaction()
}
```

Convenience constructors: `open_file(path)`, `open_memory()`, and the keyed variants `open_with_key(config, key)`, `open_file_with_key(path, key)`, and `open_memory_with_key(key)`. The key is a `std.crypto.SipKey` for `bsqlite` keyed hash tables (HashDoS protection on untrusted data); it can also be set on the config with `.with_hash_key(key)`. `execute_script` runs a `;`-separated multi-statement script with no parameters, stops at the first failing statement, and returns the change count of the last statement that reported one.

## Use transactions and savepoints

```blood
conn.begin()?
conn.execute_params("INSERT INTO users (email) VALUES (?)", [neotales.db.Value.text("b@x.io")])?
conn.savepoint("sp1")?
conn.execute_params("INSERT INTO users (email) VALUES (?)", [neotales.db.Value.text("c@x.io")])?
conn.rollback_to_savepoint("sp1")?
conn.release_savepoint("sp1")?
conn.commit()?
```

`begin_immediate()` takes the reserved write lock up front (`BEGIN IMMEDIATE`) when several connections contend for one file. `rollback()` aborts the open transaction. Closing a connection with a transaction still open rolls it back.

## Provide the `Db` service

```blood
provide { std.sys.Host, neotales.db.sqlite.SqliteDb(cfg) } {
    assert neotales.db.Db.dialect() == .Sqlite
    let runner = neotales.db.MigrationRunner.new(.Sqlite)
    runner.apply_all(migrations)?
    let rows = neotales.db.Db.query("SELECT email FROM users WHERE email = ?", [
        neotales.db.Value.text("a@x.io"),
    ])?
}
```

For a keyed engine, provide `SqliteDbWithKey(config, key)` instead. Migrations, schema plans compiled for `.Sqlite`, and compiled builder queries all run against this layer unchanged.

## Pool connections

```blood
provide { std.sys.Host } {
    let pool = neotales.db.sqlite.SqlitePool.new(
        neotales.db.sqlite.SqlitePoolConfig.new(cfg).with_max_size(4u64))?
    defer neotales.db.sqlite.SqlitePool.close_all(move pool)

    var conn = pool.acquire()?
    assert pool.in_use_count() == 1u64
    pool.release(move conn)
}
```

A connection returned mid-transaction is rolled back before it goes back to idle. Poisoned connections are closed instead of pooled. `pool.discard(move conn)` closes without pooling, `pool.is_dead()` reports whether the pool has been closed, and `SqlitePoolConfig.with_hash_key(key)` builds pooled connections with a keyed engine. A `:memory:` pool stays capped at one connection.

## Handle errors

Engine failures map onto `neotales.db.DbError`: unsupported engine features become `UnsupportedDialect`, SQL and usage failures become `Query`, and configuration problems become `InvalidConfig`. Messages come from the engine and never echo bound values.

```blood
let tag = try {
    conn.execute_params("INSERT INTO users (email) VALUES (?)", [neotales.db.Value.text("a@x.io")])?
    "ran"
} catch {
    neotales.db.DbError.ConstraintViolation { .. } => "conflict",
    _ => ?,
}
```
