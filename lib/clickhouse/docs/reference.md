# neotales.clickhouse reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Transport seam

`ClickhouseTransport` is a service with `round_trip(request)` and `recorded()`. Layers provided:

| Layer | Behavior |
| --- | --- |
| `ClickhouseTransport.Tcp(address)` | Plain TCP to `"host:port"`; needs `std.sys.Net` and `std.sys.Dns` |
| `ClickhouseTransport.TcpTimeout(address, timeout_ms)` | Same, with an explicit timeout |
| `ClickhouseTransport.Fixture(responses)` | Scripted responses in order, records requests; exhaustion fails with `Connection` |

Client methods come in direct and `*_via` pairs: `ping`, `query`, `execute`, `query_named`, `execute_named`, and `insert_json_rows`. Direct methods need `std.sys.Net` and an IP-literal host or localhost. `ClickhouseClient.new(config)` validates the config and fails closed on `tls == true`; it never dials.

## Protocol and authentication

Requests are HTTP `POST`s to the ClickHouse HTTP interface: the SQL goes in the body, parameters become query parameters, and the response body is decoded as JSON or JSONCompact (chunked transfer encoding is decoded; other transfer codings fail with `Protocol`). `ClickhouseRequest` (with `get`, `post`, `with_header`, `with_body`, `with_text`, `with_host`, `to_bytes`, `try_to_bytes`, `validate`, `describe`, and `redacted_headers`) and `ClickhouseResponse` (`text`, `empty`, `body_text`, `header`, `exception_code`) are the wire types, and `parse_response` and `parse_response_text` decode raw bytes.

Authentication is HTTP basic credentials from `with_credentials` or `with_password`, plus the database from `with_database` and extra settings from `with_setting(name, value)`. Passwords are redacted in `describe()` output and in `redacted_headers`. `ClickhouseConfig.authority()` renders `host:port`.

| Config | Behavior |
| --- | --- |
| `tls == false` (default) | Plaintext HTTP |
| `tls == true` (including `https` and `clickhouses` URL schemes) | `Connection("TLS requires tls.io; use plaintext http for now")` at client construction |

## Types

`ClickhouseValue` variants: `Null`, `Bool(bool)`, `Int(i64)`, `UInt(u64)`, `Float(f64)`, `Str(str)`, and `Bytes(Vec<u8>)`, with helpers `bool`, `int`, `uint`, `float`, `text`, `bytes`, plus `is_null`, `type_name`, `ch_type_name`, and `encode_param`. Positional `?` parameters rewrite to typed `{pN:Type}` parameters (`rewrite_positional_params`); named parameters encode through `encode_named_params`.

Response decoding maps the signed integer family (`Int8` to `Int256`), the unsigned family (`UInt8` to `UInt256`), and `Float32` and `Float64` to typed values. `String`, dates, decimals, `UUID`, arrays, maps, and types without a typed decoder, including `Nullable(...)` wrappers around them, arrive as `Str`. `Bytes` values are sent as text; ClickHouse `String` round-trips the bytes. Result statistics ride along in `ClickhouseStatistics`.

Row getters: `get`, `get_at`, `get_i64`, `get_u64`, `get_f64`, `get_str`, `get_bool`, `get_bytes`, `is_null`, failing with `ClickhouseError` on a missing column or type mismatch.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | Plaintext HTTP direct and through `ClickhouseTransport` (TCP, TCP with timeout, fixture), chunked responses | HTTPS (`tls == true` fails closed), the native TCP protocol (port 9000) |
| Queries | `ping`, `query`, `execute`, named and positional parameters, JSONEachRow inserts | `RETURNING`, interactive transactions |
| Authentication | Basic user and password, database selection, per-request settings | TLS client certificates, JWT or other auth schemes |
| Types | Signed and unsigned integers, floats, bool, text, bytes, null; everything else decoded as text | Typed decimals, dates, arrays, and nested types as distinct value variants |
| Pooling | `ClickhousePool` with validation on acquire | Blocking checkout past `max_size` |
