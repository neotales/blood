# neotales.db.mysql

The `neotales.db` adapter for MySQL: a thin conversion layer
and the `MysqlDb` service layer over the standalone
[`neotales.mysql`](../../mysql/README.md) client. All protocol,
auth, pooling, and TLS details live in that package; this one
maps its types onto the unified `neotales.db` surface
(`Value`, `Row`, `QueryResult`, `DbError`, the `Db` service,
the fluent query builders, and `MigrationRunner`).

## Install

```blood
Package {
    name: "neotales.db.mysql"
    deps: [Dep { name: "neotales.db" }, Dep { name: "neotales.mysql" }]
}
```

## The `MysqlDb` layer

```blood
provide { std.sys.Host, neotales.db.mysql.MysqlDb(cfg) } {
    assert neotales.db.dialect() == .Mysql
    let _ = neotales.db.execute(
        "CREATE TABLE users (id BIGINT PRIMARY KEY, email VARCHAR(255) NOT NULL)", [])?
    let inserted = neotales.db.execute(
        "INSERT INTO users (id, email) VALUES (?, ?)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("alice@example.com")],
    )?
    assert inserted.rows_affected == 1u64
    let found = neotales.db.query(
        "SELECT email FROM users WHERE id = ?",
        [neotales.db.Value.int(1i64)],
    )?
    assert found.rows[0u64].clone().get_str("email")? == "alice@example.com"
}
```

`MysqlDb(config)` opens one `neotales.mysql.MysqlConnection`
and checks it out of a one-slot channel per statement (the same
pattern as `SqliteDb`), so a failed statement leaves the layer
usable; the connection is closed when the `provide` block
exits. It reports `Dialect.Mysql` (`?` placeholders, backtick
quoting), so everything compiled for `.Mysql` runs against it
directly.

## Fluent query builders and migrations

```blood
let insert = neotales.db.insert_into(.Mysql, "items", ["id", "name", "active", "score", "payload", "note"])
    .row([
        neotales.db.Value.int(1i64),
        neotales.db.Value.text("widget"),
        neotales.db.Value.bool(true),
        neotales.db.Value.float(2.5),
        neotales.db.Value.blob([222u8, 173u8, 190u8, 239u8]),
        neotales.db.Value.Null,
    ])
    .build()?
let _ = neotales.db.execute_compiled(insert)?

let select = neotales.db.select(.Mysql, "items")
    .columns(["id", "name"])
    .where_eq("id", neotales.db.Value.int(1i64))
    .build()?
let found = neotales.db.query_compiled(select)?

let update = neotales.db.update(.Mysql, "items")
    .set("name", neotales.db.Value.text("gadget"))
    .where_eq("id", neotales.db.Value.int(1i64))
    .build()?
let _ = neotales.db.execute_compiled(update)?

let delete = neotales.db.delete_from(.Mysql, "items")
    .where_eq("id", neotales.db.Value.int(1i64))
    .build()?
let _ = neotales.db.execute_compiled(delete)?
```

Migrations work unchanged, with the MySQL bookkeeping table
(`ENGINE=InnoDB`):

```blood
let runner = neotales.db.mysql.migration_runner()
// identical to neotales.db.MigrationRunner.new(.Mysql)
let applied_now = runner.apply_all([m1, m2])?
let again = runner.apply_all([m1, m2])?   // 0: idempotent
let statuses = runner.status([m1, m2])?   // both .Applied
```

Helpers in this package: `dialect()` (`.Mysql`),
`migration_runner()`, `migration_table_sql()`, and
`config_from_url(url)` (parses a `mysql://` URL into a core
`MysqlConfig`, mapping failures to `DbError` without ever
echoing the URL).

## Conversions

`src/adapter.blood` converts in both directions:
`to_mysql_value` / `from_mysql_value`, `to_mysql_params`,
`from_mysql_row` / `from_mysql_rows`, `from_mysql_result`, and
`from_mysql_error`. Two behaviours to know:

- **Booleans.** MySQL has no native boolean: sending
  `Value.Bool` works (it travels as an 8-byte integer), but a
  `BOOLEAN`/`TINYINT(1)` column reads back as `Value.Int(1)` /
  `Value.Int(0)`, so `Row.get_bool` will not accept it — use
  `get_i64` for such columns (or the standalone client's
  `MysqlRow.get_bool`, which accepts both). The core
  `last_insert_id` has no `neotales.db` counterpart and is
  dropped by `from_mysql_result`.
- **Errors.** `InvalidConfig` → `DbError.InvalidConfig`;
  `Connection`/`Auth`/`Protocol` → `DbError.Connection`;
  `TypeMismatch` → `DbError.TypeMismatch`; `ColumnNotFound` →
  `DbError.NotFound`; a server constraint violation (see
  `MysqlError.is_constraint_violation`) →
  `DbError.ConstraintViolation`; any other server error →
  `DbError.Query`. Server-error messages are reduced to
  `"mysql error <code>"` because the server's own text can
  embed parameter values; use the standalone client for the
  full text.

## Tests

`blood test lib/db/mysql` runs conversion/dialect/migration
unit tests (`src/db_mysql_tests.blood`) plus a live `mysql:8.4`
integration test (`src/db_mysql_live_tests.blood`, gated on
Docker availability) exercising the layer end to end: dialect,
migrations (apply + idempotency + status), and CRUD with every
`neotales.db.Value` type through the fluent builders. As in the
core package's live tests, the container request is built
locally with a TCP readiness wait because the harness's log
wait cannot see mysqld's stderr ready line — see
`lib/mysql/README.md`.
