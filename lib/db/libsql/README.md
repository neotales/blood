# neotales.db.libsql

The `neotales.db` adapter for libSQL/Turso, sitting on top of the
standalone `neotales.libsql` Hrana HTTP client.

## The two-package split

| Package | Namespace | Role |
| --- | --- | --- |
| `lib/libsql/` | `neotales.libsql` | Standalone Hrana v2/v3 HTTP client & codec. Zero dependency on `neotales.db`; its own `HranaValue` / `HranaRow` / `HranaResult` / `LibsqlConfig` / `LibsqlError` shapes. |
| `lib/db/libsql/` | `neotales.db.libsql` | This package: a thin adapter over `neotales.libsql` + `neotales.db`. Converts values/rows/results/errors and provides the `neotales.db.Db` service layer. |

> **Note:** until the `neotales.db` API rename lands, this package
> still reports `neotales.db.Dialect.Libturso` (the dialect is
> rendered `"libturso"` by `neotales.db` today).

## Install

```blood
Package {
    name: "neotales.db.libsql"
    deps: [
        Dep { name: "neotales.db" },
        Dep { name: "neotales.libsql" }
    ]
    test_deps: [
        Dep { name: "neotales.test_containers_lite" }
    ]
}
```

All declarations live in `namespace neotales.db.libsql`.

## Conversions

- `to_hrana_value(v: neotales.db.Value) -> neotales.libsql.HranaValue`
  (`Bool(true/false)` → `Int(1/0)` — libSQL has no boolean type,
  and booleans read back as integers)
- `from_hrana_value(v: neotales.libsql.HranaValue) -> neotales.db.Value`
- `to_hrana_params(params) -> Vec<neotales.libsql.HranaValue>`
- `to_hrana_statement(compiled: neotales.db.CompiledQuery) -> neotales.libsql.HranaStatement`
- `from_hrana_row(row: neotales.libsql.HranaRow) -> neotales.db.Row`
- `from_hrana_result(res: neotales.libsql.HranaResult) -> neotales.db.QueryResult`
  (`affected_row_count` becomes `rows_affected`)
- `to_db_error(err: neotales.libsql.LibsqlError) -> neotales.db.DbError`
  (`Protocol` becomes `Query`; server messages carry through —
  they never contain the auth token or a response body)

Thin wrappers over the standalone client, all in `DbError` terms:
`client_for(config)`, `execute_with(client, sql, params)`,
`query_with(client, sql, params)`, `execute_batch(client,
statements)`, and `begin_transaction(client)`. Fluent-builder
aliases `select_from`, `update_table`, `insert_into`, and
`delete_from` forward to the `neotales.db` builders.
`migration_table_sql()` returns the libSQL bookkeeping DDL.

## The `Db` service layer

```blood
let cfg = neotales.libsql.LibsqlConfig.from_url("http://127.0.0.1:8080")?
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    assert neotales.db.Db.dialect() == .Libturso
    neotales.db.Db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY)", [])?
}
```

`pub layer LibsqlDb(config: neotales.libsql.LibsqlConfig): neotales.db.Db
needs { std.sys.Net } fails { neotales.db.DbError }` — constructing
the layer validates the config (via `client_for`), maps failures to
`DbError`, and fails closed for TLS endpoints (`libsql://`,
`https://`, `wss://`), exactly like `neotales.libsql.LibsqlClient`.
`execute` discards `RETURNING` rows (per the `Db` service
contract); use `query` to keep them. Because the layer executes one
statement per pipeline request, migration `up_sql`/`down_sql`
scripts should hold a single statement each.

## Migrations and fluent builders

```blood
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    // Migrations (the runner is dialect-checked against the layer).
    let runner = neotales.db.MigrationRunner.new(.Libturso)
    // equivalently: neotales.db.libsql.migration_runner()
    let applied = runner.apply_all([migration])?
    let statuses = runner.status([migration])?
    let rolled = runner.rollback([migration], 1u64)?

    // Fluent builders, executed through the Db layer.
    let inserted = neotales.db.insert_into(.Libturso, "users", ["id", "email"])
        .row([neotales.db.Value.int(1i64), neotales.db.Value.text("a@x.io")])
        .build()?
    neotales.db.execute_compiled(inserted)?

    let selected = neotales.db.libsql.select_from(.Libturso, "users")
        .columns(["id", "email"])
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    let rows = neotales.db.query_compiled(selected)?
    assert rows.rows[0].clone().get_str("email")? == "a@x.io"

    let updated = neotales.db.libsql.update_table(.Libturso, "users")
        .set("email", neotales.db.Value.text("b@x.io"))
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(updated)?

    let deleted = neotales.db.delete_from(.Libturso, "users")
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(deleted)?
}
```

`execute_batch(client, statements)` runs compiled queries as one
atomic server-side Hrana batch on a standalone
`neotales.libsql.LibsqlClient`, returning one
`neotales.db.QueryResult` per statement.

## Scope

Plaintext `http://` endpoints only today (one short-lived
HTTP/1.1 connection per pipeline request), with TLS endpoints
failing closed — see `neotales.libsql` for the full Hrana HTTP vs
WebSocket / embedded-replica / TLS discussion. Errors never
contain the auth token, the request URL, or a response body.

## Tests

- `src/db_libsql_tests.blood` — unit tests: every
  `Value` ↔ `HranaValue` conversion (including `Bool` → `Int`),
  `HranaRow` → `Row`, `HranaResult` → `QueryResult`,
  `LibsqlError` → `DbError` mapping for every variant (no secret
  leakage), the `LibsqlDb` layer dialect check and fail-closed TLS
  check, and fluent query-builder (`insert_into`, `select_from`,
  `update_table`, `delete_from`) SQL rendering for `.Libturso`.
- `src/db_libsql_live_tests.blood` — live tests against
  `ghcr.io/tursodatabase/libsql-server:latest` via
  `neotales.test_containers_lite.libsql_request()`, gated on
  `is_available()`, always stopping the container, with a readiness
  retry loop: migrations through
  `provide { LibsqlDb(cfg) }` (`MigrationRunner.new(.Libturso)`:
  `apply_all` / `applied` / `status` / `rollback`) and the fluent
  builders (`insert_into`, `select_from`, `update_table`,
  `delete_from`) executed via `neotales.db.execute_compiled` /
  `neotales.db.query_compiled` across all `Value` types (`Null`,
  `Bool`, `Int`, `Float`, `Text`, `Blob`).
