# neotales.db.d1 reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Layers and helpers

| Item | Shape |
| --- | --- |
| `Db.D1` layer | `neotales.db.Db` over `D1Config` via built-in TCP; needs `std.sys.Net`; rejects HTTPS endpoints |
| `Db.D1WithTransport` layer | `neotales.db.Db` over a provided `neotales.d1.D1Transport` |
| `dialect()` | Returns `.D1` |
| `migration_runner()`, `migration_table_sql()` | Runner and ledger DDL fixed to `.D1` |
| `client_for(config)`, `plain_client_for(config)` | Build a `neotales.d1.D1Client`, mapping failures to `DbError` |
| `query_with`, `execute_with`, `execute_batch` | Transport variants (need `D1Transport`) |
| `query_with_tcp`, `execute_with_tcp`, `execute_batch_tcp` | Direct-dial variants (need `std.sys.Net`, fail closed on HTTPS) |
| `select_builder`, `insert_builder`, `update_builder`, `delete_builder` | `neotales.db` builders fixed to `.D1` |

## Protocol and authentication

The client speaks the Cloudflare D1 HTTP API: `POST /accounts/{account_id}/d1/database/{database_id}/query` for one statement (or `/raw` for raw rows) and `/batch` for a batch, with an `Authorization: Bearer <token>` header. Requests encode parameters as typed JSON values; responses decode the `result` array plus `meta` (rows read and written, last row id, bookmark) and the `errors` array into `D1Error` values, which this adapter maps onto `DbError` with the token scrubbed.

`D1Config.new(account_id, database_id, api_token)` defaults to the Cloudflare API endpoint (`https://api.cloudflare.com/client/v4`) and a default timeout. Because the built-in TCP transport has no TLS, the default HTTPS endpoint fails closed on the TCP path; configure `.with_endpoint("http://...")` for a local emulator or proxy, or supply a transport that terminates TLS itself. `D1Config.validate` rejects empty ids and tokens, malformed endpoints, and control characters. `describe()` never prints the token.

Sessions and read-your-writes consistency live on the client (`D1Session`, `D1Bookmark` in `neotales.d1`): `client.with_session(D1Session.first_primary())` pins reads to the primary. The adapter layer does not manage sessions for you.

## Type mapping

Conversion between `neotales.db.Value` and `neotales.d1.D1Value` is variant-for-variant with no coercion at this layer: `Null`, `Bool`, `Int(i64)`, `Float(f64)`, `Text`, and `Blob`. Wire round-trips apply the D1 API rules: booleans travel as integers and read back as integers, and floats must be finite (the adapter rejects NaN and infinities at bind time with `DbError`). `RETURNING` is supported on this dialect, so inserts can return rows through `query`.

| `neotales.db.Value` | `D1Value` | On the wire |
| --- | --- | --- |
| `Null` | `Null` | `null` |
| `Bool(b)` | `Bool(b)` | `1` or `0`; reads back as `Int` |
| `Int(n)` | `Int(n)` | JSON number; must fit the JS-safe integer range the server accepts |
| `Float(x)` | `Float(x)` | JSON number; finite only |
| `Text(s)` | `Text(s)` | JSON string |
| `Blob(bytes)` | `Blob(bytes)` | Byte array form in the D1 JSON encoding |

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Transport | Built-in plaintext TCP to an `http://` endpoint, or a provided `D1Transport` (TCP, TCP-for-config, fixture) | HTTPS on the built-in TCP path (fails closed; use a proxy or a TLS-capable transport) |
| Queries | `query`, `execute`, compiled statements, batches, `RETURNING` | Interactive transactions (D1 has none; use a batch for one round trip) |
| Statements | One statement per request part; multi-statement text is split by the adapter | A single request carrying un-split multi-statements |
| Migrations | `MigrationRunner` fixed to `.D1`, ledger DDL, token-scrubbed errors | Session and bookmark management in the layer (use the `neotales.d1` client directly) |
| Types | The full `Value` set, with finite-float validation | Typed nulls, decimals, and dates as distinct shared types |
