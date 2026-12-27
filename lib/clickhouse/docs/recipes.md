# neotales.clickhouse recipes

Back to the [README](../README.md). See also the [reference](reference.md). For the shared `neotales.db` service, see `neotales.db.clickhouse`.

## Configure the client

`ClickhouseConfig.new()` defaults to `localhost:8123`, user `default`, database `default`, plaintext HTTP. `validate()` rejects empty hosts, port 0, timeouts of 0, and settings or credentials containing HTTP header control characters.

```blood
let cfg = neotales.clickhouse.ClickhouseConfig.new()
    .with_host("127.0.0.1")
    .with_port(8123u64)
    .with_credentials("blood", "bloodpass")
    .with_database("blooddb")
    .with_timeout_ms(10000u64)
    .with_setting("max_execution_time", "60")
cfg.validate()?
let shown = cfg.describe()
let home = cfg.authority()
```

Or parse a URL. Schemes `http` and `clickhouse` are plaintext; `https` and `clickhouses` set `tls`, which then fails closed at client construction. A TLS scheme combined with an explicit `secure=0` (or `tls=0`) parameter also fails closed instead of downgrading.

```blood
let url = neotales.clickhouse.ClickhouseUrl.parse("http://alice:s3cr3t@db.internal:8123/shop?max_rows=10")?
let cfg = url.to_config()
let described = url.describe()
```

## Ping, query, and execute directly

```blood
provide { std.sys.Host } {
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?
    assert client.ping()?

    let found = client.query("SELECT id, name FROM items WHERE id = ?", [
        neotales.clickhouse.ClickhouseValue.int(7i64),
    ])?
    assert found.rows[0u64].clone().get_str("name")? == "widget"

    client.execute("INSERT INTO items VALUES (?, ?)", [
        neotales.clickhouse.ClickhouseValue.int(8i64),
        neotales.clickhouse.ClickhouseValue.text("bob"),
    ])?
}
```

Direct methods dial `std.sys.Net` themselves, so the host must be an IP literal or localhost. Positional parameters rewrite to typed `{p0:Int64}`-style parameters; an unquoted `$` in the SQL outside a quoted region is rejected.

## Run through a transport

```blood
provide { neotales.clickhouse.ClickhouseTransport.Tcp("db.internal:8123") } {
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?
    let found = client.query_via("SELECT name FROM items WHERE id = ?", [
        neotales.clickhouse.ClickhouseValue.int(7i64),
    ])?
}
```

Named-parameter forms take `Vec<(str, ClickhouseValue)>`: `query_named` and `execute_named` directly, `query_named_via` and `execute_named_via` through a transport.

In tests, script the wire with the fixture transport. Each `round_trip` records the request and answers with the next scripted response in order; an exhausted script fails with `Connection`.

```blood
provide { neotales.clickhouse.ClickhouseTransport.Fixture([
    neotales.clickhouse.ClickhouseResponse.text(200, "Ok.\n"),
]) } {
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?
    assert client.ping_via()?
}
```

## Insert JSONEachRow rows

```blood
provide { std.sys.Host } {
    let client = neotales.clickhouse.ClickhouseClient.new(cfg)?
    let inserted = client.insert_json_rows("items", [
        [("id", neotales.clickhouse.ClickhouseValue.int(1i64)), ("name", neotales.clickhouse.ClickhouseValue.text("widget"))],
    ])?
    assert inserted == 1u64
}
```

Table names go through the same identifier quoting rules as the rest of the client: backtick-quoted, with backslashes and embedded backticks escaped or rejected. `encode_json_each_row(rows)` exposes the encoder on its own.

## Read typed values from results

```blood
assert result.rows[0u64].clone().get_i64("id")? == 7i64
assert result.rows[0u64].clone().get_str("name")? == "widget"
assert result.rows[0u64].clone().get_u64("count")? == 3u64
assert result.rows[0u64].clone().get_bool("flag")?
assert result.rows[0u64].clone().is_null("note")?
let raw = result.rows[0u64].clone().get("name")?
let by_index = result.rows[0u64].clone().get_at(0u64)?
```

`ClickhouseResult.from_rows(columns, rows)` and `ClickhouseRow.new(columns, values)` build results by hand (for example in tests or decoders), and `ClickhouseColumn.new(name, ch_type)` carries the server type name alongside each column. `decode_json`, `decode_json_compact`, and `decode_json_compact_bytes` parse response bodies directly.

## Pool clients

```blood
provide { std.sys.Host } {
    let pool = neotales.clickhouse.ClickhousePool.new(
        neotales.clickhouse.ClickhousePoolConfig.new(cfg).with_max_size(2u64))?
    defer neotales.clickhouse.ClickhousePool.close_all(move pool)

    var client = pool.acquire()?
    assert client.ping()?
    pool.release(move client)
    assert pool.idle_count() == 1u64
}
```

`ClickhousePoolConfig.with_validate_on_acquire(bool)` pings a reused client before handing it out. `pool.is_closed()` reports whether `close_all` has run.

## Handle errors

Failures are `ClickhouseError` values: `Connection` for transport and dial failures (including the fail-closed TLS config), `Query` for server exceptions (with the server exception code available through `ClickhouseError.code(err)`), `Protocol` for malformed or unsupported response framing, and `InvalidConfig` for bad configs and requests. `describe(err)` renders one secret-free line and `kind(err)` returns the stable tag.

```blood
let tag = try {
    client.query("SELECT * FROM missing_table", [])?
    "ran"
} catch {
    neotales.clickhouse.ClickhouseError.Query { .. } => "query",
    neotales.clickhouse.ClickhouseError.Connection { .. } => "connection",
    _ => ?,
}
```
