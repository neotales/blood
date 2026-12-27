# neotales.db.libsql

Adapts the libSQL Hrana client to the `neotales.db.Db` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/libsql --name neotales.db.libsql
```

The adapter depends on `neotales.db` and `neotales.libsql`. TLS endpoints (`libsql://`, `https://`, `wss://`) fail closed through the client and surface as `DbError.Connection`; there is no plaintext fallback.

## What you can do

**Provide libSQL as the `Db` service.** 🗄️ `LibsqlDb` needs `std.sys.Net`. The dialect is `.Libsql` (`?` placeholders, double-quoted identifiers, `RETURNING` supported). Construction validates the config and rejects TLS endpoints without dialing.

```blood
let cfg = neotales.libsql.LibsqlConfig
    .from_url("http://127.0.0.1:8080")?
    .with_auth_token("my-token")
    .with_hrana_version(neotales.libsql.HranaVersion.V3)
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    assert neotales.db.Db.dialect() == .Libsql
    let rows = neotales.db.Db.query("SELECT name FROM items WHERE id = ?", [
        neotales.db.Value.int(1i64),
    ])?
    assert rows.rows[0u64].clone().get_str("name")? == "widget"
}
```

**Convert values for Hrana explicitly.** ✨ `to_hrana_params` and `to_hrana_statement` keep query values in the libSQL client types. `Bool` becomes `Int(1)` or `Int(0)` because libSQL has no boolean type, and booleans read back as `Int`.

```blood
let compiled = neotales.db.insert_into(.Libsql, "items", ["id", "name"])
    .row([neotales.db.Value.int(1i64), neotales.db.Value.text("widget")])
    .build()?
let statement = neotales.db.libsql.to_hrana_statement(compiled)
let values = neotales.db.libsql.to_hrana_params([
    neotales.db.Value.bool(true),
    neotales.db.Value.Null,
])
```

**Run statements through a client you hold.** 🔌 `query_with` and `execute_with` run one statement on a `LibsqlClient`; `execute_batch` runs compiled statements as one Hrana batch. `client_for` builds the client and maps its construction failures onto `DbError`.

```blood
var client = neotales.db.libsql.client_for(cfg)?
let result = neotales.db.libsql.query_with(client, "SELECT name FROM items WHERE id = ?", [
    neotales.db.Value.int(1i64),
])?
```

**Build statements with the dialect-fixed aliases.** 🧱 `select_from`, `insert_into`, `update_table`, and `delete_from` fix the dialect to `.Libsql`.

```blood
let found = neotales.db.query_compiled(
    neotales.db.libsql.select_from("items").where_eq("id", neotales.db.Value.int(1i64)).build()?)?
let inserted = neotales.db.libsql.insert_into("items", ["id", "name"])
    .row([neotales.db.Value.int(2i64), neotales.db.Value.text("gadget")])
    .build()?
neotales.db.execute_compiled(inserted)?
```

**Apply migrations and begin client transactions.** 🧭 `migration_runner()` fixes the runner to `.Libsql`. For interactive transactions, `begin_transaction(client)` returns the client-level `LibsqlTransaction`: the `Db` layer itself is autocommit per statement.

```blood
provide { std.sys.Host, neotales.db.libsql.LibsqlDb(cfg) } {
    neotales.db.libsql.migration_runner().apply_all(migrations)?
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
