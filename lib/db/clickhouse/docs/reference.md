# neotales.db.clickhouse reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Layers and helpers

| Item | Shape |
| --- | --- |
| `ClickhouseDb` layer | `neotales.db.Db` over `ClickhouseConfig`; needs `std.sys.Net`; plaintext HTTP only |
| `ClickhouseDbWithTransport` layer | `neotales.db.Db` over a provided `neotales.clickhouse.ClickhouseTransport` |
| `dialect()` | Returns `.Clickhouse` |
| `config_from_url(url)` | `ClickhouseUrl.parse(url)?.to_config()`, failures mapped to `DbError` |
| `select(table)`, `insert_into(table, columns)`, `delete_from(table)` | `neotales.db` builders fixed to `.Clickhouse` |
| `migration_runner()` | `MigrationRunner` fixed to `.Clickhouse` |
| `migration_table_sql()` | ClickHouse ledger DDL |

## Protocol and authentication

The underlying `neotales.clickhouse` client speaks HTTP to the ClickHouse HTTP interface (port 8123 by default): a `POST` with the SQL in the request body, parameters bound as typed `{pN:Type}` query parameters after the adapter rewrites each `?`, and results decoded from the JSON or JSONCompact response formats. Authentication is basic credentials (`with_credentials(user, password)` or `with_password`) plus an optional database (`with_database`) and extra settings (`with_setting(name, value)`), sent as headers and query parameters that `describe()` redacts.

| Config | Behavior |
| --- | --- |
| `tls == false` (default) | Plaintext HTTP. Direct methods accept IP-literal hosts and localhost |
| `tls == true` | Fails closed with `DbError.Connection` at client construction. Never downgrades to plaintext |
| Hostname needed | Use `ClickhouseDbWithTransport` with `ClickhouseTransport.Tcp(address)` (needs `std.sys.Net` and `std.sys.Dns`) |

Settings keywords in SQL (for example a `SETTINGS` clause) are passed through by the adapter; its parameter rewrite skips dollar-quoted and quoted regions when scanning for `?`.

## Type mapping

Conversion is variant-for-variant between `neotales.db.Value` and `neotales.clickhouse.ClickhouseValue`:

| `neotales.db.Value` | `ClickhouseValue` | Notes |
| --- | --- | --- |
| `Null` | `Null` | |
| `Bool(b)` | `Bool(b)` | |
| `Int(n)` | `Int(n)` | Signed types, `Int64` and narrower |
| (no unsigned variant) | `UInt(u64)` | Decodes from ClickHouse unsigned columns; the shared `Value` has no unsigned variant, so check the client column types before converting large values |
| `Float(x)` | `Float(x)` | `Float64` and `Float32` on decode |
| `Text(s)` | `Str(s)` | `String`, dates, and every type without a typed decoder arrive as text |
| `Blob(bytes)` | `Bytes(bytes)` | Sent as text; ClickHouse `String` round-trips the bytes |

Result decoding in the client maps the signed integer family (`Int8` through `Int256`), the unsigned family (`UInt8` through `UInt256`), and `Float32` and `Float64` to typed values, and leaves everything else (including dates, `Decimal`, `UUID`, arrays, and `Nullable(...)` wrappers around untyped bases) as text. `RETURNING` is not supported on this dialect (`Dialect.supports_returning(.Clickhouse)` is false), so the builders reject `.returning(...)` at build time.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | Plaintext HTTP direct to IP literals, or through a provided `ClickhouseTransport` (TCP, TCP with timeout, fixture) | HTTPS: a `tls == true` config fails closed |
| Queries | `execute` and `query` through `Db`, compiled builder statements, positional and named parameters, JSONEachRow inserts through the client | `RETURNING`, interactive multi-statement transactions (ClickHouse mutations are asynchronous) |
| DDL and migrations | Schema plans rendered for `.Clickhouse`, `MigrationRunner` on this provider, explicit engine SQL in migrations | Engine and ordering-key rendering in the shared schema builder (write the `ENGINE = ...` clause in migration SQL) |
| Types | The `Value` set above, plus `UInt` on the client side | A distinct unsigned, decimal, date, or array type in `neotales.db.Value` |
| Pooling | Pooling lives in `neotales.clickhouse` (`ClickhousePool`) | A pool inside this adapter layer (the layer holds one client config) |
