# neotales.libsql reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Client shape

`LibsqlClient` is stateless (it holds only its config): every operation is one short-lived HTTP/1.1 connection carrying one pipeline request with `Connection: close` framing. `LibsqlClient.new(config)` validates the config and fails closed on TLS configs; it never dials. Methods: `execute`, `query`, `batch`, `sequence`, `begin`, and `config`.

`LibsqlTransaction` (from `begin()`): `execute`, `query`, `commit`, `rollback`, `is_closed`, `baton`, and `base_url`. A `Show` rendering redacts the baton.

## Protocol and authentication

Requests go to `POST {base_path}/v2/pipeline` (Hrana v2, the default) or `/v3/pipeline` (Hrana v3), where the base path comes from `with_base_path` or the URL path. Each pipeline is a JSON array of stream requests (`execute`, `batch`, `sequence`, `close`), each statement carrying its SQL, arguments, and a `want_rows` flag. Responses are `stream` arrays of execute, batch, sequence, and close results, or per-request errors decoded into `HranaError`.

| Endpoint | Behavior |
| --- | --- |
| `http://host[:port]` | Plaintext, default port 80. An auth token is accepted only for loopback hosts |
| `libsql://`, `https://`, `wss://` | TLS normalized (default port 443), then `LibsqlClient.new` fails with `Connection("TLS requires tls.io; use a plaintext http endpoint")` |
| `ws://` | Mapped to plaintext HTTP |

Authentication is a bearer token (`with_auth_token`), sent in the `Authorization` header and redacted by `describe()`. Tokens with whitespace or control characters, and tokens over remote plaintext endpoints, fail validation. Baton redirects are revalidated against the original config origin (scheme, host, and port must match; TLS redirects fail closed) before the token is forwarded. Response and header sizes are bounded by `MAX_RESPONSE_BYTES` and `MAX_HEAD_BYTES`, and chunked bodies decode through `decode_chunked_wire`.

URL parsing (`LibsqlConfig.from_url`, `LibsqlUrl.parse`) rejects userinfo in URLs, fragments, query strings, hosts with header control characters, and ports outside `1..=65535`. `host_header()` renders the `Host` header value.

## Types

`HranaValue` variants: `Null`, `Int(i64)`, `Float(f64)`, `Text(str)`, and `Blob(Vec<u8>)`, with helpers `null`, `int`, `float`, `text`, `blob`, and `bool` (which encodes as `Int(1)` or `Int(0)`), plus `is_null`. On the wire, integers are string-encoded, blobs are base64, and null is JSON `null` (`encode_value` and `decode_value` are the codec pair). Reads never produce a boolean: a stored 1 comes back as `Int(1)`.

`HranaResult` carries `columns`, `rows`, `affected_row_count`, and `last_insert_rowid` (an `Option<i64>`) fields, and `HranaResult.empty()` builds an empty one; `HranaRow` getters are `get`, `get_i64`, `get_f64`, `get_str`, `get_blob`, and `is_null`, failing with `LibsqlError` on missing columns or type mismatches. `HranaStatement.new(sql, args)` is the client-level statement type used by `batch`.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | Plaintext HTTP/1.1 Hrana v2 and v3, baton sessions, transactional batches, `sequence` scripts | TLS endpoints of every form (fail closed, never downgraded), WebSocket streaming |
| Queries | `execute`, `query` (including `RETURNING` writes), atomic `batch`, `sequence` | Multi-statement single `execute` calls (use `sequence` or `batch`) |
| Transactions | Interactive `LibsqlTransaction` with baton handling and origin-checked redirects | Automatic retry of a closed baton (re-`begin` instead) |
| Types | Null, int, float, text, blob; bool encoded as int | A boolean read-back type, typed nulls, decimals |
| Pooling | `LibsqlPool` with optional `SELECT 1` validation on acquire | Blocking checkout past `max_size` |
