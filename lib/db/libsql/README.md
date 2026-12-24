# neotales.db.libsql

The `neotales.db` adapter for libSQL/Turso, sitting on top of the
standalone `neotales.libsql` Hrana HTTP client.

## The two-package split

| Package | Namespace | Role |
| --- | --- | --- |
| `lib/libsql/` | `neotales.libsql` | Standalone Hrana v2/v3 HTTP client & codec. Zero dependency on `neotales.db`; its own `HranaValue` / `HranaRow` / `HranaResult` / `LibsqlConfig` / `LibsqlError` shapes. |
| `lib/db/libsql/` | `neotales.db.libsql` | This package: a thin adapter over `neotales.libsql` + `neotales.db`. Converts values/rows/results/errors and provides the `neotales.db.Db` service layer. |

> **Note:** this package reports `neotales.db.Dialect.Libsql`
> (rendered `"libsql"` by `neotales.db`; `"turso"` and `"libturso"`
> remain accepted aliases in `Dialect.from_name`).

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
  (built directly, without re-cloning the argument vector;
  `to_hrana_statements` converts a whole batch)
- `from_hrana_row(row: neotales.libsql.HranaRow) -> neotales.db.Row fails { DbError }`
  and `from_hrana_result(res) -> QueryResult fails { DbError }` —
  rows are validated with `neotales.db.Row.try_new`, so a ragged
  row or duplicate column names fail with `DbError.TypeMismatch`
  instead of producing an ambiguous row. (`affected_row_count`
  becomes `rows_affected`; for a `SELECT` the server reports `0`,
  which is forwarded as-is. `last_insert_rowid` has no `Db`
  counterpart and is dropped.)
- `to_db_error(err: neotales.libsql.LibsqlError) -> neotales.db.DbError`
  (`Protocol` becomes `Query`)

### Error codes and redaction

`neotales.libsql` deliberately discards the server's free-text
error message (unverified peer text) and substitutes a fixed
generic string — `"libsql query failed"` or
`"libsql constraint violation"` — while retaining the structured
server code. This adapter surfaces that code: a plain
`SQLITE_[A-Z0-9_]+` code is appended to the generic message, so a
live failure reads e.g.
`"libsql constraint violation (SQLITE_CONSTRAINT_UNIQUE)"` or
`"libsql query failed (SQLITE_BUSY)"`. Callers can therefore
distinguish unique/foreign-key/NOT NULL/CHECK violations, busy,
and syntax errors. A code that is not a plain `SQLITE_*`
identifier is dropped rather than echoed, and no mapped message
ever contains the auth token, the request URL, a response body,
or the server's free text.

Thin wrappers over the standalone client, all in `DbError` terms:
`client_for(config)`, `execute_with(client, sql, params)`,
`query_with(client, sql, params)`, `execute_batch(client,
statements)`, and `begin_transaction(client)`.
`migration_table_sql()` returns the libSQL bookkeeping DDL and
`migration_runner()` is `MigrationRunner.new(.Libsql)`.

## SQL preflight guardrails

`execute_with`, `query_with`, and `execute_batch` (and therefore
the `LibsqlDb` layer) send one statement per pipeline request on
a fresh, short-lived connection. `check_statement_sql` rejects
the following before dispatch with `DbError.InvalidConfig`
(a NUL byte in the SQL text is `DbError.TypeMismatch`); error
messages never echo the SQL text:

- session directives: `PRAGMA`, `ATTACH`, `DETACH`, and
  `load_extension(...)` anywhere in the text. On this stateless
  client a `PRAGMA` would evaporate with the per-request
  connection and `ATTACH`/`DETACH` mutate session state that
  does not exist here;
- transaction control: `BEGIN`, `COMMIT`, `END`, `ROLLBACK` —
  use `begin_transaction` for an interactive transaction or
  `execute_batch` for an atomic batch instead;
- empty SQL and multi-statement text (a single trailing `;` is
  allowed; semicolons inside literals, quoted identifiers, and
  comments do not count).

The guard is a conservative byte-level preflight keyed off the
first keyword, not a SQL parser. The pure conversion
`to_hrana_statement` does not apply it.

## Batch and transactions

- `execute_batch(client, statements)` runs compiled queries as
  **one atomic** server-side Hrana batch on a standalone
  `neotales.libsql.LibsqlClient`: either every step commits or
  the batch rolls back, and one `neotales.db.QueryResult` per
  statement is returned. This is *not*
  `neotales.db.execute_batch`, which runs statements
  non-atomically, one by one, on the `Db` service.
- `begin_transaction(client)` opens a baton transaction with a
  bare `BEGIN` (not `BEGIN IMMEDIATE` — no write lock is taken
  up front) and returns the standalone client's non-linear
  `LibsqlTransaction` handle. There is no `TxDb` service layer,
  no savepoints, and no drop-time rollback: drive the handle
  through `neotales.libsql` to `commit()`/`rollback()`, and
  finish it explicitly — forgetting leaks the server-side baton
  session until the server expires it. A statement error poisons
  the handle (further use fails closed), as in `neotales.libsql`.

## The `Db` service layer

```blood
let cfg = neotales.libsql.LibsqlConfig.from_url("http://127.0.0.1:8080")?
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    assert neotales.db.Db.dialect() == .Libsql
    neotales.db.Db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY)", [])?
}
```

`pub layer LibsqlDb(config: neotales.libsql.LibsqlConfig): neotales.db.Db
needs { std.sys.Net } fails { neotales.db.DbError }` — constructing
the layer validates the config (via `client_for`), maps failures to
`DbError`, and fails closed for TLS endpoints (`libsql://`,
`https://`, `wss://`), exactly like `neotales.libsql.LibsqlClient`.
`execute` discards any `RETURNING` rows the server sends (per the
`Db` service contract; `rows_affected` is preserved); use `query`
to keep them. Because the layer executes one statement per
pipeline request, migration `up_sql`/`down_sql` scripts should
hold a single statement each (the preflight guard enforces this).

## Migrations and fluent builders

```blood
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    // Migrations (the runner is dialect-checked against the layer).
    let runner = neotales.db.libsql.migration_runner()
    let applied = runner.apply_all([migration])?
    let statuses = runner.status([migration])?
    let rolled = runner.rollback([migration], 1u64)?

    // Fluent builders (dialect fixed to libsql by this adapter),
    // executed through the Db layer.
    let inserted = neotales.db.libsql.insert_into("users", ["id", "email"])
        .row([neotales.db.Value.int(1i64), neotales.db.Value.text("a@x.io")])
        .build()?
    neotales.db.execute_compiled(inserted)?

    let selected = neotales.db.libsql.select_from("users")
        .columns(["id", "email"])
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    let rows = neotales.db.query_compiled(selected)?
    assert rows.rows[0].clone().get_str("email")? == "a@x.io"

    let updated = neotales.db.libsql.update_table("users")
        .set("email", neotales.db.Value.text("b@x.io"))
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(updated)?

    let deleted = neotales.db.libsql.delete_from("users")
        .where_eq("id", neotales.db.Value.int(1i64))
        .build()?
    neotales.db.execute_compiled(deleted)?
}
```

The fluent-builder aliases `select_from(table)`,
`update_table(table)`, `insert_into(table, columns)`, and
`delete_from(table)` fix the dialect to `.Libsql` (there is no
dialect parameter; use `neotales.db.select` etc. directly for
other dialects).

### Migration limitations (read before relying on `plan()`)

- **Non-atomic DDL + ledger.** `MigrationRunner` executes each
  migration's DDL and its ledger write as separate autocommit
  requests (one pipeline request per statement on this adapter),
  not wrapped in `BEGIN IMMEDIATE`. A failure mid-run can strand
  schema/ledger state (applied DDL with no ledger row, or vice
  versa). Prefer idempotent, single-statement migrations.
- **`plan()` fails on a fresh database.** `plan()` (and
  `status()` before anything is applied) probes the ledger table
  and treats only a recognisable missing-table error as "empty
  ledger". The mapped libSQL error is
  `"libsql query failed (SQLITE_ERROR)"` (no table name survives
  redaction), which `neotales.db.is_missing_table_error` cannot
  recognise, so `plan()` propagates the error instead of
  reporting every migration pending. Workaround: create the
  ledger first with `Db.execute(migration_table_sql(), [])?`
  (or run `apply_all` once), after which `plan()` works.
  Fixing this properly needs a ledger-existence probe in
  `neotales.db` — it is not papered over here by matching a bare
  `SQLITE_ERROR`, which would misclassify syntax/permission
  errors as an empty ledger.

## Scope and known limitations

Plaintext `http://` endpoints only today (one short-lived
HTTP/1.1 connection per pipeline request, full result buffered —
no cursor streaming or row-count cap), with TLS endpoints
(`libsql://`, `https://`, `wss://`) failing closed — see
`neotales.libsql` for the full Hrana HTTP vs WebSocket /
embedded-replica / TLS discussion. Errors never contain the auth
token, the request URL, or a response body. Residual items owned
by `neotales.libsql` (not this adapter): there is no read/send
deadline beyond the connect timeout (reads poll on a CPU-bound
attempt budget), so a stalled peer can busy-wait; and the
baton transaction handle must be finished explicitly (see
above). There is no `TxDb` layer for libSQL.

## Tests

- `src/db_libsql_tests.blood` — unit tests: every
  `Value` ↔ `HranaValue` conversion (including `Bool` → `Int`
  and `i64` extremes), `to_hrana_statements` batch conversion,
  `HranaRow` → `Row` (including duplicate-column and ragged-row
  rejection via `Row.try_new`), `HranaResult` → `QueryResult`,
  `LibsqlError` → `DbError` mapping for every variant plus the
  real `HranaError.to_libsql_error` path (peer free text scrubbed,
  structured `SQLITE_*` codes surfaced, unsafe codes dropped),
  the `check_statement_sql` preflight guard, the `LibsqlDb`
  layer dialect check, fail-closed TLS (`libsql://`/`https://`/
  `wss://`) and auth-token handling (loopback token accepted,
  never rendered by `describe()`), `migration_runner()` /
  `migration_table_sql()`, and fluent query-builder
  (`insert_into`, `select_from`, `update_table`, `delete_from`)
  SQL rendering for `.Libsql`.
- `src/db_libsql_live_tests.blood` — live tests against
  `ghcr.io/tursodatabase/libsql-server:latest` via
  `neotales.test_containers_lite.libsql_request()`. All three
  are tagged `@tag("live")`: run them explicitly with
  `blood test lib/db/libsql --tag live` on a Docker host, or
  exclude them with `--skip-tag live`. Under an explicit live
  selection they fail (rather than pass vacuously) when Docker
  is unavailable. They always stop the container and use a
  readiness retry loop. Coverage: migrations through
  `provide { LibsqlDb(cfg) }` (`apply_all` / `applied` /
  `status` / `rollback`), `plan()` against an existing empty
  ledger, the fluent builders executed via
  `neotales.db.execute_compiled` / `neotales.db.query_compiled`
  across all `Value` types (`Null`, `Bool`, `Int`, `Float`,
  `Text`, `Blob`), `RETURNING` discarded by `execute` but kept
  by `query`, live constraint/query error codes, the preflight
  guard end-to-end, atomic `execute_batch` (commit and rollback
  on a failing step), and `begin_transaction` (commit, rollback,
  and fail-closed use of a finished handle).
