# neotales.db.postgres reference

Back to the [README](../README.md). See also the [recipes](recipes.md).

## Protocol and authentication

The client speaks the PostgreSQL v3 wire protocol over TCP: startup, simple query, and the extended query protocol (parse, bind, describe, execute, sync) for parameterized statements. `PgConnection.cancel` sends a cancel request using the backend pid and secret key from `ReadyForQuery` and `AuthenticationOk` handling.

Authentication methods handled in `PgConnection.connect`:

| Server request | Handling |
| --- | --- |
| `AuthenticationOk` | Accepted only from a state that legitimately followed a password answer or verified SCRAM proof |
| Cleartext password (kind 3) | Answered only on a loopback host or with `allow_weak_auth` |
| MD5 password (kind 5) | Same loopback or weak-auth gate; `md5_password_response(password, user, salt)` builds the reply |
| SASL (kind 10, 11, 12) | SCRAM-SHA-256 only: the mechanism list must contain exactly `SCRAM-SHA-256`, the server proof is verified before the connection is trusted, and non-SCRAM mechanisms fail |

SCRAM helpers in `auth.blood`: `scram_client_first`, `scram_client_first_random`, `scram_client_final`, `scram_verify_server_final`, `scram_generate_nonce`, and `scram_initial_response`.

## TLS (`SslMode`)

Variants: `Disable`, `Prefer` (default), `Require`, `VerifyCa`, `VerifyFull`, parsed by `SslMode.from_name` from `disable`, `prefer`, `require`, `verify-ca`, and `verify-full`.

| Mode | Behavior |
| --- | --- |
| `Disable` | Sends `StartupMessage` directly. Loopback-only unless `allow_insecure_plaintext` is set |
| `Prefer` | Sends an `SSLRequest`. Server reply `N` proceeds in plaintext; reply `S` fails closed because the TLS upgrade cannot be completed yet |
| `Require`, `VerifyCa`, `VerifyFull` | Fail closed before dialing with `Connection("TLS upgrade requires tls.io")`. Never a silent downgrade |

`PgConfig.validate` also bounds ports and timeouts (connect and I/O timeouts must be in `1..=300000` ms; `statement_timeout_ms` in `0..=300000`, where 0 omits the startup parameter). `PgConfig.startup_params` returns the `(user, database, application_name, statement_timeout)` parameter list sent at startup. The retained password is zeroized and cleared from the connection and client configs as soon as authentication completes, so `config()` on a live connection does not hand the password back.

## Types

Parameters and rows use `neotales.db.Value` (`Null`, `Bool`, `Int(i64)`, `Float(f64)`, `Text`, `Blob`) against PostgreSQL `$1` placeholders. Wire decoding accepts the text format for the common types: bool (OID 16, reads `t` and `f` only), the integer OIDs, float4 and float8 (700 and 701), text and varchar, and bytea in its hex format. Binary-format column results fail with `TypeMismatch("binary-format postgres column is not supported")`, and an unsupported bytea format fails the same way. Values the decoder does not type specifically arrive as text.

`transaction_status()` returns the `ReadyForQuery` byte: 73 (`I`, idle), 84 (`T`, in transaction), or 69 (`E`, failed transaction).

## Layers and pool

| Item | Shape |
| --- | --- |
| `PgDb` layer | `neotales.db.Db` over one connection; needs `std.sys.Net` and `std.sys.Random` |
| `PgTxDb` layer | `neotales.db.TxDb` over one connection; wrong or stale handles fail closed |
| `PgPool` | Linear pool, `PgPoolConfig.new(conn).with_max_size(n).with_validate_on_acquire(bool)`; `acquire`, `release`, `discard`, `close_all`, `idle_count`, `in_use_count`, `max_size`, `config` |
| `PgConnection` | Linear; `connect`, `query`, `query_params`, `execute`, `execute_params`, `begin`, `commit`, `rollback`, `cancel`, `close`, `backend_pid`, `transaction_status`, `is_closed`, `is_ready`, `is_poisoned`, `config` |

`migration_table_sql()` in this package returns the PostgreSQL ledger DDL; the shared `neotales.db.migration_table_sql(.Postgres)` renders the same shape.

## Supported vs not yet supported

| Area | Supported | Not yet supported |
| --- | --- | --- |
| Connection | TCP dial by IP literal, startup parameters, connect and I/O timeouts, cancel | Hostname resolution in the client (resolve before connecting), Unix sockets |
| TLS | `Disable` plaintext and `Prefer` plaintext fallback on `N` | Completing the TLS upgrade for `Prefer` on `S`, and `Require`, `VerifyCa`, `VerifyFull` entirely |
| Authentication | `AuthenticationOk`, cleartext and MD5 behind the loopback or weak-auth gate, SCRAM-SHA-256 with server-proof verification | `SCRAM-SHA-256-PLUS` and other SASL mechanisms, certificate authentication |
| Queries | Simple query, extended protocol with typed parameters, `RETURNING` through `query`, multi-statement parameterless scripts | Binary-format result columns, prepared-statement reuse across calls (each parameterized call is a fresh parse and bind) |
| Transactions | Direct `begin` and `commit` and `rollback` on `PgConnection`, `PgTxDb` layer with isolation levels | Concurrent transactions on one `PgDb` connection (use the pool) |
| Pooling | Bounded pool with validation probe, quarantine of poisoned or in-transaction connections, `DISCARD ALL` on release | Blocking checkout past `max_size` (it fails with `pool exhausted`) |
