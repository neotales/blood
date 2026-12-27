# neotales.clickhouse

Query ClickHouse over HTTP with a Blood client, transport seam, and JSON codecs.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/clickhouse --name neotales.clickhouse
```

No FFI; the package has no runtime dependencies.

## What you can do

- 📊 Execute queries and inserts with typed parameters.
- 🔌 Use direct networking or a provided transport.

## Examples

```blood
let url = neotales.clickhouse.ClickhouseUrl.parse(
    "http://alice:s3cr3t@db.internal:8123/shop")?
let cfg = url.to_config()
cfg.describe()
// http://alice@db.internal:8123/shop (password redacted)
```

Use the transport path for hostname resolution; direct client methods accept IP-literal hosts and localhost.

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
        [neotales.clickhouse.ClickhouseValue.Int(1i64), neotales.clickhouse.ClickhouseValue.Str("widget")])?
}
```

## Licence

Licensed under [MIT](../../LICENSE.md).
