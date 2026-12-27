# neotales.d1 reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Transport seam

`D1Transport` is a service with `round_trip(request)` and `recorded()`. Layers provided:

| Layer | Behavior |
| --- | --- |
| `D1Transport.Tcp(address)` | Plain TCP to an IP-literal address; needs `std.sys.Net`; token in plaintext |
| `D1Transport.TcpForConfig(address, config)` | TCP with the config timeout; fails closed when the config endpoint is HTTPS |
| `D1Transport.Fixture(responses)` | Scripted `D1HttpResponse`s in order, records requests |

Client methods come in transport and `*_tcp` pairs: `query`, `execute`, `execute_with_meta`, `query_raw`, and `batch`. The `*_tcp` forms dial `std.sys.Net` directly from the config endpoint and fail closed with `Connection` on any `https://` endpoint, because Blood has no TLS transport yet. Transport methods delegate wire security to the provided transport.

## Protocol and authentication

Requests target the Cloudflare D1 HTTP API:

| Endpoint (relative to the config endpoint) | Use |
| --- | --- |
| `/accounts/{account_id}/d1/database/{database_id}/query` | One statement, named rows back |
| `/accounts/{account_id}/d1/database/{database_id}/raw` | One statement, raw columnar rows back |
| `/accounts/{account_id}/d1/database/{database_id}/batch` | Many statements in one request |

Parameters encode as typed JSON values (`encode_statement`, `encode_query`, `encode_batch`, `params_to_json` and their checked twins). Responses decode the `result` array with `meta` and `success`, plus the `errors` array into `D1ApiError` values. HTTP status mapping (`d1_error_for_status`, `map_http_error`) turns 4xx and 5xx responses into `D1Error` values; `decode_query_response` and `decode_raw_response` parse bodies directly, with `_status` variants for non-200 bodies. Chunked transfer encoding is decoded; other transfer codings fail with `Protocol`. Response size and header size are bounded by `MAX_RESPONSE_BYTES` and `MAX_HEAD_BYTES`.

Authentication is a bearer token from `D1Config.new(account_id, database_id, api_token)`, sent as `Authorization: Bearer ...` and redacted by `describe()` and `redacted_headers`. `D1HttpRequest` builders include `with_authorization`, `with_bookmark`, `with_session`, `with_header`, `with_host`, `with_body`, and `with_json`, with `validate` rejecting header injection through names, values, bookmarks, and tokens.

Sessions: `D1Session` and `D1Bookmark` model the `X-D1-Session` consistency headers. `FirstPrimary` pins to the primary, `FirstUnconstrained` starts unconstrained, and `Opaque(str)` carries a server-returned bookmark; `header_value()` renders each for the wire and `is_bookmark_safe` plus `validate` keep unsafe strings out.

## Types

`D1Value` variants: `Null`, `Bool(bool)`, `Int(i64)`, `Float(f64)`, `Text(str)`, and `Blob(Vec<u8>)`, with helpers `bool`, `int`, `float`, `text`, and `blob`, plus `is_null` and `type_name`. The checked encoders (`value_to_json_checked`, `params_to_json_checked`, `D1Statement.to_json_checked`) reject values the wire cannot carry, such as non-finite floats and integers outside the JS-safe range (`JS_SAFE_INT_MAX`). Booleans travel as integers and read back as `Int`; a server never reports a boolean through this encoding. `D1Row` getters (`get`, `get_i64`, `get_f64`, `get_str`, `get_bool`, `get_blob`, `is_null`) fail with `D1Error` on missing columns or type mismatches.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | Built-in TCP to `http://` endpoints, provided transports (TCP, TCP-for-config, fixture), emulator and proxy endpoints | HTTPS on the built-in TCP path (fails closed), hostname resolution in the TCP layer |
| Queries | Single statements, raw results, batches, `RETURNING`, meta reporting | Interactive transactions (D1 has none) |
| Sessions | First-primary, first-unconstrained, and opaque bookmarks on the client and pool | Session management in the `neotales.db.d1` layer |
| Types | The full `D1Value` set with checked encoding | Typed nulls, decimals, and dates as distinct types; boolean read-back |
| Pooling | `D1Pool` with optional session reset on release | Blocking checkout past `max_size` |
