# neotales.mysql reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Protocol

The client speaks the MySQL client/server protocol over TCP to an IP-literal host. Capability flags include long password, protocol 41, secure connection, plugin auth, transactions, connect with database, length-encoded client data, and deprecate EOF semantics. Incoming buffer sizes are bounded (`MAX_INBOX_BYTES` 64 MiB, `MAX_HANDSHAKE_PACKET_BYTES` 64 KiB) and result metadata is bounded (`MAX_METADATA_BYTES`, `MAX_PACKET_PAYLOAD`, `MAX_RESULT_COLUMNS`, `MAX_RESULT_ROWS`).

Statement routing:

| Call shape | Protocol |
| --- | --- |
| No parameters (`execute`, `query`, DDL, transaction control) | Text protocol, `COM_QUERY` |
| With parameters (`execute_params`, `query_params`) | Prepared protocol: `COM_STMT_PREPARE`, `COM_STMT_EXECUTE`, `COM_STMT_CLOSE` (always closed, even on failure) |

`dial(config)` resolves nothing: it connects by address under the connect timeout. `write_all(fd, data)` and `close_quiet(fd)` are the socket helpers.

## Authentication

Handshake v10 with plugin negotiation. Supported plugins and flows:

| Flow | Handling |
| --- | --- |
| `mysql_native_password` (and empty plugin name on pre-plugin-auth servers) | `scramble_native_password(password, seed)` |
| `caching_sha2_password` fast auth (`0x03`) | `scramble_caching_sha2(password, seed)` |
| `caching_sha2_password` full auth (`0x04`) | Request the server RSA public key (`0x02`), then `encrypt_caching_sha2_rsa(pem, password, seed)` (RSAES-OAEP-SHA1, restricted to the documented key sizes, moduli, and exponents), gated to numeric loopback or `allow_plaintext_rsa` |
| Auth switch requests | Parsed and answered with the new plugin and seed, bounded by `MAX_AUTH_ROUNDS` |
| `mysql_clear_password` | Fails: cleartext passwords require TLS |
| Any other plugin | Fails with `Auth("unsupported mysql authentication plugin")` |

`sha1(data)` is the exported hash helper behind the scrambles. The plaintext password is dropped from retained connection state after the handshake.

## TLS (`SslMode`)

Variants: `Disable`, `Prefer` (default), `Require`, `VerifyCa`, `VerifyFull`, parsed by `SslMode.from_name` from `disable`, `prefer`, `require`, `verify-ca` and `verify_ca`, and `verify-full`. There is no TLS termination yet (`tls.io` is not wired): `Require`, `VerifyCa`, and `VerifyFull` fail closed before dialing, and `Prefer` proceeds in plaintext exactly like `Disable`, so a `Prefer` connection to a non-loopback host is plaintext and must be treated as such.

## Types

`MysqlValue` variants: `Null`, `Bool(bool)`, `Int(i64)`, `Float(f64)`, `Text(str)`, and `Blob(Vec<u8>)`, with helpers `null`, `bool`, `int`, `float`, `text`, and `blob`, plus `is_null` and `type_name`. `Bool` has no native MySQL type: it is sent as an 8-byte integer parameter, and `BOOLEAN` or `TINYINT(1)` columns read back as `Int(1)` or `Int(0)`.

Column decoding: integers to `Int`, floats to `Float`, `BIT` to int, decimals and temporals to text, binary-charset columns (and binary protocol rows) to `Blob`, and everything else to text. Enum and set columns are recognised by their flags (`ColumnDef.is_enum`, `is_set`, `is_unsigned`, `is_binary_charset`) and still decode as text. Binary parameter encoding derives the parameter types from the values (`binary_param_types`, `binary_null_bitmap`, `encode_binary_params`).

Row getters come in named and positional forms: `get`, `get_at`, `get_i64`, `get_i64_at`, `get_opt_i64_at`, `get_f64`, `get_f64_at`, `get_str`, `get_str_at`, `get_bool`, `get_blob`, `get_blob_at`, `is_null`, `is_null_at`, and `column_index`. `MysqlResult` carries `rows`, `rows_affected`, and `last_insert_id`.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | MySQL protocol over TCP to IP literals, text and prepared protocols, `COM_PING`, `COM_RESET_CONNECTION`, connection reset on pool release | TLS upgrade (`Require`, `VerifyCa`, `VerifyFull` fail closed), hostname dialing, Unix sockets |
| Authentication | `mysql_native_password`, `caching_sha2_password` fast and full auth, auth switching, loopback-gated plaintext RSA | `mysql_clear_password`, `sha256_password` beyond the caching path, TLS client certificates |
| Queries | `execute`, `query`, `execute_params`, `query_params`, `ping`, `begin`, `commit`, `rollback`, `reset_connection` | `RETURNING`, multiple result sets from one call, cursor fetch |
| Types | Null, bool as int, int, float, text, blob; BIT as int; decimals and temporals as text | Unsigned values above `i64` as a distinct type, spatial and JSON as distinct types (they decode as text or blob) |
| Pooling | `MysqlPool` with validation probe, broken and in-transaction quarantine, reset on release | Blocking checkout past `max_size` |
| Ownership | Move semantics through pools and channels, descriptor reset on close | `.clone()` on a connection (it aliases the file descriptor; do not use it) |
