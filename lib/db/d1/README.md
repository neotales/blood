# neotales.db.d1

The `neotales.db` adapter for Cloudflare D1: a thin layer that
sits on top of the standalone `neotales.d1` client/codec package
and the shared `neotales.db` API. It converts values, rows,
results, and errors between the two type systems and provides the
`Db.D1` / `Db.D1WithTransport` provider layers, so D1 speaks
`Dialect.D1` (`?` placeholders, `"ident"` quoting, `RETURNING`
supported) through the same fluent query builders, schema
builder, and migration runner as every other `neotales.db`
provider.

For the raw HTTP client, wire codec, session/bookmark semantics,
and TLS/transport caveats, see the `neotales.d1` package README.

## Install

```blood
Package {
    name: "neotales.db.d1"
    deps: [
        Dep { name: "neotales.db" },
        Dep { name: "neotales.d1" }
    ]
}
```

## Conversions

All conversions are variant-for-variant (no coercion):

- `db_value_to_d1(v)` / `d1_value_to_db(v)` — `Value` ↔ `D1Value`
  for every variant; `db_params_to_d1` / `d1_params_to_db` for
  parameter lists, and `statement_from_compiled(compiled)` to turn
  a `neotales.db.CompiledQuery` into a `neotales.d1.D1Statement`.
- `d1_row_to_db(row)` / `db_row_to_d1(row)` and
  `d1_rows_to_db(rows)`.
- `d1_query_result_to_db(result)` / `d1_raw_result_to_db(result)` →
  `QueryResult`. `rows_affected` is `meta.changes` when the
  statement changed rows, otherwise the returned row count (so a
  plain `SELECT` reports its row count, matching
  `QueryResult.from_rows`).
- `d1_error_to_db(err)` — `D1Error` → `DbError`: `Auth` becomes
  `Connection` and `Protocol` becomes `Query` (the `neotales.db`
  taxonomy has neither); every other variant keeps its kind and
  message. Messages never carry the API token (the client already
  scrubs them).
- `migration_table_sql()` — the D1 `_neotales_migrations` DDL
  (`neotales.db.migration_table_sql(.D1)`).

## `Db.D1` layer

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")

provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    assert neotales.db.Db.dialect() == .D1
    let runner = neotales.db.MigrationRunner.new(.D1)
    runner.apply_all(migrations)?
}
```

`Db.D1(cfg)` dials the config endpoint per statement over plain
TCP (`std.sys.Net`) and fails closed with `DbError.Connection` on
`https://` endpoints, because Blood has no TLS transport yet (see
the `neotales.d1` README). Point it at an `http://` endpoint — a
local emulator or a TLS-terminating proxy — or use
`Db.D1WithTransport`.

`Db.D1WithTransport(cfg)` is the same wiring over the provided
`neotales.d1.D1Transport`, for socket-free wiring tests:

```blood
provide {
    neotales.d1.D1Transport.Fixture([neotales.d1.D1HttpResponse.json(200u64, body)]),
    neotales.db.d1.Db.D1WithTransport(cfg),
} {
    let result = neotales.db.Db.query("SELECT * FROM t", [])?
}
```

`execute` discards `RETURNING` rows (per the `Db` service
contract) and reports `meta.changes` as `rows_affected`; use
`query` when you need the rows back.

## Fluent builders & migrations

```blood
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    // DDL from the schema builder.
    let plan = neotales.db.SchemaBuilder.new()
        .create_table(neotales.db.TableBuilder.new("items").id().text("name").integer("qty"))
        .build()
    for stmt in plan.statements(.D1)? {
        neotales.db.Db.execute(stmt, [])?
    }

    // INSERT ... RETURNING through query_compiled.
    let ins = neotales.db.insert_into(.D1, "items", ["name", "qty"])
        .row([neotales.db.Value.text("widget"), neotales.db.Value.int(3i64)])
        .returning(["id", "name"])
        .build()?
    let inserted = neotales.db.query_compiled(ins)?
    assert inserted.rows[0].clone().get_str("name")? == "widget"

    // SELECT / UPDATE / DELETE builders compile for Dialect.D1 too.
    let sel = neotales.db.select(.D1, "items").where_eq("id", neotales.db.Value.int(1i64)).build()?
    let rows = neotales.db.query_compiled(sel)?
    let upd = neotales.db.update(.D1, "items").set("qty", neotales.db.Value.int(4i64)).where_eq("id", neotales.db.Value.int(1i64)).build()?
    neotales.db.execute_compiled(upd)?
    let del = neotales.db.delete_from(.D1, "items").where_eq("id", neotales.db.Value.int(1i64)).build()?
    neotales.db.execute_compiled(del)?

    // Migrations: MigrationRunner.new(.D1) against Db.D1.
    let runner = neotales.db.MigrationRunner.new(.D1)
    runner.apply_all([migration])?
}
```

## Testing

```sh
blood test lib/db/d1
```

Unit tests (`src/db_d1_tests.blood`) cover every conversion
(`Value`, `Row`, `QueryResult`, `DbError`), `Db.D1WithTransport`
wiring over `D1Transport.Fixture`, the fluent builders compiled
for `Dialect.D1`, and `MigrationRunner.new(.D1)` against a fixture
transport. Live tests (`src/db_d1_live_tests.blood`) run the same
flows against a local `127.0.0.1:0` HTTP/1.1 D1 emulator backed by
`neotales.db.sqlite` (a test dependency): `provide { Db.D1(cfg) }`
with `SchemaBuilder` DDL, parameterized CRUD across every value
type via the fluent builders (including `RETURNING`), auth/SQL/
constraint error mapping, and `MigrationRunner.new(.D1)` — plus
the `D1Transport.Tcp` + `Db.D1WithTransport` path.
