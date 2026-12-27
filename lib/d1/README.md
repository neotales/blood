# neotales.d1

Encodes Cloudflare D1 requests and results, and runs them through a configurable HTTP transport.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/d1 --name neotales.d1
```

HTTPS endpoints fail closed on the built-in TCP path because Blood has no TLS transport yet; transport-based methods delegate wire security to the supplied transport. Point `*_tcp` calls at a local emulator or a TLS-terminating proxy.

## What you can do

**Create typed statements.** 🌐 `D1Statement` pairs SQL with `D1Value` parameters, and `encode_statement` renders the JSON request body. Values keep their explicit type end to end.

```blood
let statement = neotales.d1.D1Statement.new(
    "SELECT name FROM users WHERE id = ?",
    [neotales.d1.D1Value.int(7i64)],
)
let body = neotales.d1.encode_statement(statement)?
```

**Configure the client.** ⚙️ `D1Config.new(account_id, database_id, api_token)` defaults to the Cloudflare API endpoint. `validate()` rejects empty ids, endpoints with control characters, and malformed ports. `describe()` never prints the token.

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")
cfg.validate()?
let shown = cfg.describe()
```

**Query over the built-in TCP transport.** 🔌 The `*_tcp` methods need `std.sys.Net`, dial IP literals, and fail closed on `https://` endpoints. `execute_tcp` returns the affected count; `query_tcp` returns rows; `batch_tcp` runs many statements in one request.

```blood
provide { std.sys.Host } {
    var client = neotales.d1.D1Client.new(cfg)?
    let rows = client.query_tcp("SELECT name FROM users WHERE id = ?", [
        neotales.d1.D1Value.int(7i64),
    ])?
    assert rows[0u64].clone().get_str("name")? == "ada"
}
```

**Run through a transport instead.** 🧪 Provide `D1Transport.TcpForConfig(address, config)` for a TCP endpoint with the config timeout applied, or `D1Transport.Fixture([...])` in tests. The non-`_tcp` methods (`query`, `execute`, `batch`) run over the provided transport.

```blood
provide { neotales.d1.D1Transport.Fixture([]) } {
    var client = neotales.d1.D1Client.new(cfg)?
}
```

**Pin sessions with bookmarks.** 🔖 `D1Session.first_primary()` and `D1Session.first_unconstrained()` start a session; opaque bookmarks returned by the server advance it. `client.with_session(...)` and `client.bookmark()` carry the state.

```blood
var client = neotales.d1.D1Client.new(cfg)?
    .with_session(neotales.d1.D1Session.first_primary())
let bookmark = client.bookmark()
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../LICENSE.md)
