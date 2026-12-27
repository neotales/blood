# neotales.db.libsql reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Layers and helpers

| Item | Shape |
| --- | --- |
| `LibsqlDb` layer | `neotales.db.Db` over `LibsqlConfig`; needs `std.sys.Net` |
| `dialect()` helpers on aliases | Builders fixed to `.Libsql`: `select_from`, `insert_into`, `update_table`, `delete_from` |
| `migration_runner()`, `migration_table_sql()` | Runner and ledger DDL fixed to `.Libsql` |
| `client_for(config)` | Builds a `LibsqlClient`, mapping construction failures to `DbError` |
| `begin_transaction(client)` | Opens a client-level `LibsqlTransaction` |
| `query_with`, `execute_with`, `execute_batch` | One-statement and batch execution on a held client |
| `check_statement_sql(sql)` | Rejects empty, comment-only, NUL-bearing, and multi-statement SQL before sending |

## Protocol and authentication

The client speaks Hrana v2 or v3 over HTTP/1.1 pipeline requests (`/v2/pipeline` by default, `/v3/pipeline` for `HranaVersion.V3`, under an optional base path from `with_base_path`). Each operation is one short-lived connection carrying one pipeline request. Authentication is a bearer token (`with_auth_token`), sent as an `Authorization` header and redacted by `describe()`.

| Endpoint | Behavior |
| --- | --- |
| `http://host[:port]` | Plaintext, port default 80. A token is accepted only for loopback hosts |
| `libsql://host[:port]` | Normalized to TLS, port default 443, then fails closed in `LibsqlClient.new` |
| `https://` and `wss://` | TLS, fails closed the same way. Never a silent downgrade to plaintext |
| `ws://` | Mapped to plaintext HTTP |

Config validation rejects empty hosts and zero ports, timeouts of 0, base paths that are not absolute or contain spaces or backslashes, and tokens with whitespace or control characters. A baton redirect to a different origin, a `ws` endpoint, or a TLS endpoint fails closed rather than forwarding the token.

## Type mapping

| `neotales.db.Value` | `HranaValue` | Notes |
| --- | --- | --- |
| `Null` | `Null` | |
| `Bool(true)` and `Bool(false)` | `Int(1)` and `Int(0)` | libSQL has no boolean type; booleans read back as `Int`, and `from_hrana_value` never produces `Bool` |
| `Int(n)` | `Int(n)` | String-encoded on the wire |
| `Float(x)` | `Float(x)` | |
| `Text(s)` | `Text(s)` | |
| `Blob(bytes)` | `Blob(bytes)` | Base64 on the wire |

`RETURNING` is supported on this dialect, so a write that returns rows works through `query`.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | Plaintext HTTP Hrana v2 and v3, baton transactions, transactional batches | TLS endpoints of every form (fail closed), WebSocket transport |
| Queries | `query`, `execute`, compiled statements, transactional `execute_batch`, `RETURNING` through `query` | Multi-statement single calls (rejected by `check_statement_sql`; use a batch) |
| Transactions | Client-level `LibsqlTransaction` via `begin_transaction`, atomic batches | A `TxDb` service layer (`Db` here is autocommit per statement) |
| Types | The `Value` set with bool-to-int coercion both ways | A boolean read-back type, typed nulls, decimals |
| Pooling | Pooling lives in `neotales.libsql` (`LibsqlPool`) | A pool inside this adapter layer |
