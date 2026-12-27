# neotales.db.mssql reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Layers and helpers

| Item | Shape |
| --- | --- |
| `Db.Mssql` layer | `neotales.db.Db` over `MssqlConfig`; needs `std.sys.Net`; one connection, session-normalized, autocommit |
| `dialect()` | Returns `.Mssql` |
| `SESSION_NORMALIZATION_SQL`, `SESSION_OPTIONS_VERIFY_SQL` | The session setup and verification statements run on every (re)connect |
| `config_from_url(url)` | Parses an MSSQL URL into `MssqlConfig`, failures mapped to `DbError` |
| `select_builder`, `insert_builder`, `update_builder`, `delete_builder` | Builders fixed to `.Mssql` |
| `migration_runner()`, `migration_table_sql()` | Runner and ledger DDL fixed to `.Mssql` |
| `to_tds_value`, `from_tds_value`, `params_to_tds` | Owned value conversion |
| `to_db_row`, `to_db_result`, `to_db_error` | Owned row, result, and error conversion |
| `validate_params`, `validate_statement` | Pre-send checks on values and placeholder counts |
| `error_poisons_connection`, `is_connection_error_number`, `is_constraint_violation_number` | Error classification |

## Protocol and authentication

The underlying `neotales.mssql` client speaks TDS 7.4 over TCP to an IP-literal host: prelogin, LOGIN7 with the password obfuscated (UTF-16LE with nibble swaps, zeroized after encoding), `SQL_BATCH` for parameterless statements, and RPC `sp_executesql` for parameterized ones. Every packet carries the `ALL_HEADERS` block with the transaction descriptor, which is how the client-level transaction methods scope statements. There is no FFI and no dependency beyond `neotales.db` and `neotales.mssql`.

| Config | Behavior |
| --- | --- |
| `EncryptMode.NotSupported` (default) or `Off` | Plaintext prelogin and login. Loopback only unless `allow_remote_plaintext` is set |
| `EncryptMode.On` or `Strict` | Fail closed before dialing: no TLS transport is wired in |
| Server prelogin demanding encryption | Protocol error, never a silent plaintext login |

`MssqlConfig.for_database(user, host, port, database)` defaults to `localhost:1433` with `encrypt=not_supported`. `describe()` redacts the password.

## Type mapping

Conversion between `neotales.db.Value` and `neotales.mssql.TdsValue` is variant-for-variant and moves payloads: `Null`, `Bool` (BIT), `Int(i64)`, `Float(f64)`, `Text`, and `Blob`. Parameter declarations are derived from the values (`params_declaration`, `param_type_name` in the client): integers bind as `BIGINT`, text as `NVARCHAR(MAX)`, blobs as `VARBINARY(MAX)`, floats as `FLOAT`, booleans as `BIT`, and `Null` as untyped `NVARCHAR(MAX)`. That last point matters: binding `Null` into an `INT` or `VARBINARY` column fails on the server, so use `CAST(NULL AS ...)` in SQL for typed columns.

On decode, the client handles the fixed-width numeric, money, temporal, text, and binary column types it documents, and fails with `Protocol("unsupported mssql column type")` for types outside that set. `RETURNING` is not supported on this dialect (SQL Server uses `OUTPUT` instead), so the builders reject `.returning(...)` at build time; `limit` and `offset` render through `TOP` and `OFFSET ... FETCH` shapes in compiled SQL.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | TDS 7.4 over TCP to IP-literal hosts, packet-size negotiation, session normalization on the layer | TLS encryption modes (`On`, `Strict`), hostname resolution in the client, MARS |
| Queries | Autocommit `execute` and `query`, parameterized `sp_executesql` binding, compiled builder statements | `RETURNING`, an interactive transaction API on this layer, multiple result sets beyond the first |
| Transactions | Explicit transactions on `neotales.mssql.MssqlConnection` (`begin`, `commit`, `rollback`) | `TxDb` on this adapter; a statement that leaves a transaction open discards the layer connection |
| Types | The `Value` set, with the `Null` binding caveat above | Typed nulls, decimals as a distinct shared type |
| Pooling | Pooling lives in `neotales.mssql` (`MssqlPool`) | A pool inside this adapter (the layer holds one connection) |
