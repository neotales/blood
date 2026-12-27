# neotales.db.d1

Connects Cloudflare D1 to the shared `neotales.db` query and migration APIs.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/db/d1 --name neotales.db.d1
```

`Db.D1` uses plain TCP and rejects HTTPS endpoints because Blood has no TLS transport yet. Use `Db.D1WithTransport` when supplying another transport, and point `Db.D1` at a local emulator or a TLS-terminating proxy.

## What you can do

**Provide the D1 database layer.** 🔌 `Db.D1` needs `std.sys.Net`. The dialect is `.D1` (`?` placeholders, double-quoted identifiers, `RETURNING` supported).

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    assert neotales.db.Db.dialect() == .D1
    let rows = neotales.db.Db.query("SELECT name FROM users WHERE id = ?", [
        neotales.db.Value.int(7i64),
    ])?
    assert rows.rows[0u64].clone().get_str("name")? == "ada"
}
```

**Provide the layer over your own transport.** 🌐 `Db.D1WithTransport` needs a `neotales.d1.D1Transport` and delegates wire security to it. The transport layer is also at its least surprising in tests, via `D1Transport.Fixture`.

```blood
provide { neotales.d1.D1Transport.Fixture([]), neotales.db.d1.Db.D1WithTransport(cfg) } {
    assert neotales.db.Db.dialect() == .D1
}
```

**Run queries and batches through a client.** 📦 When you hold a `neotales.d1.D1Client` yourself, `query_with`, `execute_with`, and `execute_batch` adapt compiled statements; the `*_tcp` twins dial directly and fail closed on HTTPS endpoints.

```blood
var client = neotales.db.d1.client_for(cfg)?
let found = query_with_tcp(mut client, "SELECT name FROM users WHERE id = ?", [
    neotales.db.Value.int(7i64),
])?
```

**Apply migrations.** 🧭 `migration_runner()` fixes the dialect to `.D1`. D1 executes one statement per request part, so multi-statement scripts are split by the adapter.

```blood
let migration = neotales.db.Migration.new(neotales.db.MigrationParts {
    version: "0001",
    name: "create_users",
    up_sql: "CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT);",
    down_sql: "DROP TABLE users;",
})
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    neotales.db.d1.migration_runner().apply_all([migration])?
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
