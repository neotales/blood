# neotales.db.mysql reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Layers and helpers

| Item | Shape |
| --- | --- |
| `MysqlDb` layer | `neotales.db.Db` over `MysqlConfig`; needs `std.sys.Net` and `std.sys.Random`; one connection, session-verified, no reconnect |
| `dialect()` | Returns `.Mysql` |
| `config_from_url(url)` | Parses a MySQL URL into `MysqlConfig`, failures mapped to `DbError` |
| `select_builder`, `insert_builder`, `update_builder`, `delete_builder` | Builders fixed to `.Mysql` |
| `migration_runner()`, `migration_table_sql()` | Runner and ledger DDL fixed to `.Mysql` |
| `SessionValues`, `session_hygiene_ok(values)` | The autocommit, charset, and `sql_mode` session checks |
| `to_mysql_value`, `into_mysql_value`, `to_mysql_params`, `into_mysql_params` | Shared-to-client value conversion |
| `from_mysql_value`, `into_db_value`, `from_mysql_row(s)`, `into_db_row(s)`, `from_mysql_result`, `into_db_result`, `from_mysql_error` | Client-to-shared conversion and error mapping |
| `is_auth_server_error(code, sql_state)` | Authentication-error classification |

## Protocol and authentication

The underlying `neotales.mysql` client speaks the MySQL client/server protocol over TCP to an IP-literal host: handshake v10 with protocol long password, secure connection, plugin auth, transactions, and deprecate EOF capability bits, length-encoded integers and strings, text protocol for parameterless statements (including DDL and transaction control), and the prepared protocol (`COM_STMT_PREPARE`, `COM_STMT_EXECUTE`, `COM_STMT_CLOSE`, always closing the statement) for parameterized ones.

Authentication plugins handled: `mysql_native_password` (including pre-plugin-auth servers with an empty plugin name) and `caching_sha2_password`, including the fast-auth path, auth-switch requests, and the full-auth RSA exchange (`0x04` fast-path fail, request public key `0x02`, RSAES-OAEP-SHA1 ciphertext). The plaintext RSA full-auth exchange is refused for non-loopback hosts unless `allow_plaintext_rsa` is set, because the server key travels unauthenticated. `mysql_clear_password` requires TLS and fails (`Auth("mysql_clear_password requires TLS")`).

| `SslMode` | Behavior |
| --- | --- |
| `Disable` | Plaintext |
| `Prefer` | Plaintext today (no TLS upgrade exists); behaves exactly like `Disable` |
| `Require`, `VerifyCa`, `VerifyFull` | Fail closed before dialing with `Connection("TLS upgrade requires tls.io")` |

`MysqlConfig.new()` defaults to `localhost:3306`, `ssl_mode=prefer`, charset utf8mb4. `describe()` omits the password.

## Type mapping

`neotales.db.Value` converts variant-for-variant to `neotales.mysql.MysqlValue` (`Null`, `Bool`, `Int(i64)`, `Float(f64)`, `Text`, `Blob`, plus a client-only `null()` constructor). On decode, column types map as follows in the client: integers to `Int`, floats to `Float`, `BIT` to int, decimals and temporals to text, binary-charset columns to `Blob`, and everything else to text. MySQL `BOOLEAN` is `TINYINT(1)`, so a `Bool` written through the adapter reads back as `Int(1)` or `Int(0)`. Boolean parameters are sent as 8-byte integer parameters. Unsigned values above the `i64` range fail conversion instead of wrapping. `RETURNING` is not supported on this dialect, so the builders reject `.returning(...)` at build time.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | MySQL protocol over TCP to IP-literal hosts, text and prepared protocols, MariaDB through the same dialect | TLS modes `Require`, `VerifyCa`, `VerifyFull` (fail closed), hostname dialing in the client |
| Authentication | `mysql_native_password`, `caching_sha2_password` fast and full auth with auth switching | `mysql_clear_password` (requires TLS), `sha256_password` plugin beyond the caching path |
| Session | Forced autocommit with charset and `sql_mode` hygiene verification at layer open | Transparent reconnect: a discarded connection fails the layer until it is reopened |
| Transactions | Explicit transactions on `neotales.mysql.MysqlConnection` and pooled connections | `TxDb` or any transaction service on this adapter, `RETURNING` |
| Pooling | Pooling lives in `neotales.mysql` (`MysqlPool`, resets connections on release) | A pool inside this adapter layer (it holds one connection) |
