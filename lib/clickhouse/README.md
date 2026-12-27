# neotales.clickhouse

Query ClickHouse over HTTP with a Blood client, transport seam, and JSON codecs.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/clickhouse --name neotales.clickhouse
```

No FFI; the package has no runtime dependencies. `tls == true` fails closed: there is no TLS termination yet, and a TLS config never silently downgrades to plaintext HTTP.

## What you can do

**Parse a URL and keep the password out of logs.** 📊 `ClickhouseUrl.parse` reads `http://user:pass@host:port/database` plus settings, and both `describe()` forms redact the password. `to_config()` converts to a `ClickhouseConfig`.

```blood
let url = neotales.clickhouse.ClickhouseUrl.parse(
    "http://alice:s3cr3t@db.internal:8123/shop")?
let cfg = url.to_config()
cfg.describe()
// http://alice@db.internal:8123/shop (password redacted)
```

**Ping and execute over direct networking.** 🔌 Direct methods need `std.sys.Net` and accept IP-literal hosts and localhost. Positional `?` parameters are rewritten to typed `{pN:Type}` parameters before sending.

```blood
provide { std.sys.Host } {
    let cfg = neotales.clickhouse.ClickhouseConfig.new()
        .with_host("127.0.0.1")
        .with_port(8123u64)
        .with_credentials("blood", "bloodpass")
        .with_database("blooddb")
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?
    assert client.ping()?
    client.execute("INSERT INTO items VALUES (?, ?)",
        [neotales.clickhouse.ClickhouseValue.int(1i64), neotales.clickhouse.ClickhouseValue.text("widget")])?
}
```

**Run the same calls through a transport.** 🌐 The `*_via` methods need a provided `ClickhouseTransport`. `ClickhouseTransport.Tcp(address)` resolves hostnames through `std.sys.Dns`; `ClickhouseTransport.Fixture([...])` scripts responses in tests and records every request.

```blood
provide { std.sys.Host, neotales.clickhouse.ClickhouseTransport.Fixture([
    neotales.clickhouse.ClickhouseResponse.text(200, "Ok.\n"),
]) } {
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?
    assert client.ping_via()?
}
```

**Insert JSON rows in one call.** 📥 `insert_json_rows` encodes rows as JSONEachRow and returns the inserted row count. The `*_via` twin runs over a provided transport.

```blood
let inserted = client.insert_json_rows("items", [
    [("id", neotales.clickhouse.ClickhouseValue.int(1i64)), ("name", neotales.clickhouse.ClickhouseValue.text("widget"))],
    [("id", neotales.clickhouse.ClickhouseValue.int(2i64)), ("name", neotales.clickhouse.ClickhouseValue.text("gadget"))],
])?
```

**Pool clients.** 🏊 `ClickhousePool` hands out validated clients up to `max_size` and reports idle and in-use counts. Exhaustion fails instead of dialing past the cap.

```blood
provide { std.sys.Host } {
    let pool = neotales.clickhouse.ClickhousePool.new(
        neotales.clickhouse.ClickhousePoolConfig.new(cfg).with_max_size(2u64))?
    var client = pool.acquire()?
    assert client.ping()?
    pool.release(move client)
    pool.close_all()
}
```

See the [recipes](docs/recipes.md) and the [reference](docs/reference.md) for error handling, type mapping, and the supported vs not yet supported table.

## Licence

[MIT](../../LICENSE.md)
