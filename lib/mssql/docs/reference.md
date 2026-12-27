# neotales.mssql reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Protocol and authentication

The client speaks TDS 7.4 over TCP: a `PRELOGIN` negotiation, a LOGIN7 packet (database, user, password obfuscated as UTF-16LE with nibble-swapped bytes and zeroized intermediates, client interface, and packet size), then `SQL_BATCH` for parameterless statements and RPC requests for `sp_executesql` with typed parameters. `ALL_HEADERS` carries the transaction descriptor on every message after login. Responses stream through a packet assembler and a token stream (`COLMETADATA`, `ROW`, `DONE`, `ERROR`, `INFO`, `ENVCHANGE`); `ALT METADATA` and `ALT ROW` tokens are rejected as unsupported.

| Config | Behavior |
| --- | --- |
| `EncryptMode.Off` (0x00) | Encryption off, plaintext login. Loopback-only unless `allow_remote_plaintext` |
| `EncryptMode.NotSupported` (0x02, default) | Do not require encryption, plaintext login. Same plaintext gate |
| `EncryptMode.On` (0x01) | TLS upgrade requested: fails closed before dialing (no TLS transport yet) |
| `EncryptMode.Strict` (0x03) | Strict TLS: fails closed the same way |

A server prelogin reply that demands encryption (`ENCRYPT_ON`, `ENCRYPT_REQ`, certificate or extension variants, or an unknown byte) is a protocol error, never a silent plaintext login. `trust_server_certificate` is recorded for completeness and has no effect while encryption modes fail closed. `MssqlConfig.validate` bounds packet size and message sizes, and `describe()` redacts the password. `DEFAULT_CONNECT_TIMEOUT_MS`, `DEFAULT_IO_TIMEOUT_MS`, and `DEFAULT_MAX_MESSAGE_BYTES` are the exported bounds.

There is no integrated Windows authentication and no MARS: login is SQL authentication over the obfuscated LOGIN7 password.

## Types

`TdsValue` variants: `Null`, `Bool(bool)` (BIT), `Int(i64)`, `Float(f64)`, `Text(str)`, and `Blob(Vec<u8>)`, with helpers `bool`, `int`, `float`, `text`, `blob`, plus `is_null` and `type_name`. Parameter declarations derive from the values (`param_type_name`, `params_declaration`): `Null` declares `NVARCHAR(MAX)`, `Text` declares `NVARCHAR(MAX)`, `Blob` declares `VARBINARY(MAX)`, `Int` declares `BIGINT`, `Float` declares `FLOAT`, and `Bool` declares `BIT`. The typed-null caveat follows: bind `CAST(NULL AS ...)` in SQL when a `Null` must land in a non-text column.

Column decoding covers the fixed-width integer, float, money, decimal, temporal, text (varchar, nvarchar, char, nchar, XML, and user-defined types treated as text), and binary (binary, varbinary, image, UDT bytes) families the token parser enumerates. A column type outside that set fails with `Protocol("unsupported mssql column type")`. The decoder also rejects a server flag combination where `DONE` arrives without the expected token shapes, which keeps truncated streams from masquerading as empty results.

`MssqlRow` getters: `get`, `get_at`, `try_get`, `get_i64`, `get_f64`, `get_str`, `get_bool`, `get_blob`, `is_null`, `is_null_at`, failing with `MssqlError` on missing columns, ambiguity, or type mismatch. `MssqlResult` carries `rows` and `rows_affected`, built by `from_rows`, `affected(n)`, or `empty()`.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | TDS 7.4 over TCP to IP-literal hosts, prelogin, LOGIN7 SQL authentication, packet-size negotiation, fragmented messages | TLS (`EncryptMode.On` and `Strict` fail closed), hostname resolution in the client, MARS, bulk copy |
| Queries | `SQL_BATCH` simple statements, `sp_executesql` parameterized statements, `run` returning rows plus affected count | `OUTPUT` in place of `RETURNING`, multiple result sets beyond token-stream handling, prepared-statement handle reuse |
| Transactions | `begin`, `commit`, `rollback` through the learned transaction descriptor, descriptor inspection | `SET XACT_ABORT` style automatic rollback modes in the client |
| Encryption | Plaintext modes bounded to loopback by default, explicit remote-plaintext opt-in | Any TLS mode, certificate validation (`trust_server_certificate` is recorded only) |
| Pooling | `MssqlPool` with acquire validation and in-transaction quarantine | Blocking checkout past `max_size` (it fails with `pool exhausted`) |
