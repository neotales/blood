# neotales.mssql

Standalone, pure-Blood Microsoft SQL Server support: a TDS 7.4
wire-protocol codec (sans-I/O), a live TCP client
(`MssqlConnection`), and a bounded connection pool (`MssqlPool`).
This package has **no dependency on `neotales.db`** — it speaks
only its own types (`TdsValue`, `MssqlRow`, `MssqlResult`,
`MssqlError`). The thin `neotales.db.mssql` package adapts it to
the unified `neotales.db` service.

> **Scope:** the codec is sans-I/O and unit-tested, and
> `MssqlConnection` is exercised end-to-end against a real
> `mcr.microsoft.com/mssql/server:2022-latest` container
> (PRELOGIN + LOGIN7 handshake, `SQL_BATCH` and `sp_executesql`
> RPC statements, parameterized CRUD over every value type,
> transactions tracked via `ENVCHANGE`, error recovery, and the
> pool). There is no TLS termination wired in here (Blood's
> pre-alpha/unaudited `tls`/`tls.io` packages exist but are not
> used by this package): `EncryptMode.On` and
> `EncryptMode.Strict` fail closed, a server that demands
> encryption during PRELOGIN fails the connect rather than
> downgrading to plaintext, and plaintext authentication to a
> non-loopback host is refused unless explicitly opted in
> (`with_allow_remote_plaintext(true)`), because LOGIN7 password
> obfuscation is trivially reversible. Blood is pre-alpha — do
> not use this package with production secrets.

## Install

```blood
Package {
    name: "neotales.mssql"
}
```

## Configuration

```blood
let url = neotales.mssql.MssqlUrl.parse(
    "mssql://sa:BloodTest123!@db.internal:1433/master?encrypt=off&trust_server_certificate=true")?
let cfg = url.config()
cfg.describe()
// mssql://sa@db.internal:1433/master?encrypt=off (password redacted)
```

`mssql://` (and `sqlserver://`) parse; a `#fragment` is stripped;
percent-decoding (strict UTF-8) applies to user, password, and
database; bracketed IPv6 hosts work (unbracketed IPv6 and garbage
after `]` are rejected); the query accepts `encrypt`,
`trust_server_certificate`/`trustservercertificate` (strict
boolean spellings only), `application_name`/`app_name`,
`database`/`dbname`, `packet_size`/`packetsize`,
`connect_timeout_ms`, `io_timeout_ms`, `max_message_bytes`,
`allow_remote_plaintext`, and `user`/`password`/`host`
(bracketed IPv6 accepted)/`port` overrides. The parsed result
is validated as a whole, so an override that empties the host
or user fails. `describe()` never includes the password, and
every parse/validation error is a generic `InvalidConfig` that
never echoes the URL.
`MssqlConfig.for_database(...).with_password(...).with_encrypt(...)`
builds configs without a URL.

`MssqlConfig` fields: `host`, `port` (default 1433), `user`,
`password`, `database` (empty = the server default database),
`encrypt` (default `NotSupported`, below),
`trust_server_certificate`, `app_name`, and `packet_size`
(default 4096; one of 512/1024/2048/4096/8192/16384/32768), plus
`connect_timeout_ms` (default 15000), `io_timeout_ms` (default
60000), `max_message_bytes` (default 64 MiB), and
`allow_remote_plaintext` (default false, below), each with a
`with_*` builder. `validate()` checks a non-empty host and
user, a port in 1..=65535, a supported packet size, no NUL
bytes, per-field and total LOGIN7 length limits, and bounded
positive timeouts/message cap; messages never echo field
values. Hosts must be IP literals (`std.sys.Net` connects by
address) — resolve names before handing them to `connect`.

## Encryption (`EncryptMode`)

`EncryptMode` maps to the PRELOGIN `ENCRYPTION` option:
`Off` = `ENCRYPT_OFF` (0x00), `On` = `ENCRYPT_ON` (0x01),
`NotSupported` = `ENCRYPT_NOT_SUP` (0x02), `Strict` =
`ENCRYPT_REQ` (0x03). The default is `NotSupported`, which
connects in plaintext against a stock SQL Server 2022 (whose
`ForceEncryption` defaults to off).

`On` and `Strict` request TLS, and this package does not
terminate TLS — so `MssqlConnection.connect` **fails closed**
for them with a `Connection` error before dialing, exactly like
`neotales.db.postgres` treats its TLS-required modes. A server
that answers PRELOGIN is held to an allowlist: only explicit
`ENCRYPT_OFF` (0x00) or `ENCRYPT_NOT_SUP` (0x02) proceed; any
other byte (`ENCRYPT_ON`, `ENCRYPT_REQ`, `ENCRYPT_CLIENT_CERT`
combinations 0x80/0x81/0x83, `ENCRYPT_EXT` 0x20, unknown
values) — and a missing, duplicated, or non-1-byte `ENCRYPTION`
option — fails the connect. Nothing here ever silently
downgrades an encryption request to plaintext. Plaintext modes
to a non-loopback host (`127.0.0.0/8`, `::1`, `localhost`)
likewise fail closed unless `allow_remote_plaintext` is set
explicitly. `trust_server_certificate` is recorded on the
config for callers migrating from other drivers; it has no
effect until TLS support lands (verify certificates by default
when it does).

## Wire protocol (sans-I/O)

Packet framing: the 8-byte TDS header (`packet_type`, `status`
with `0x01` = end-of-message, `0x02` = ignore, big-endian
`length` including the header, `spid`, `packet_id`, `window`).
`encode_packets` splits a payload into packets of at most
`packet_size` bytes with incrementing packet ids (mod 256) and
EOM only on the last packet; both encoders fail
`InvalidConfig` instead of wrapping the u16 length.
`PacketAssembler` reassembles whole messages from arbitrarily
chunked socket bytes with a cursor (no per-packet buffer
copies), validates that server packets are `TABULAR_RESULT`
(0x04, or `PRELOGIN` 0x12 during handshake) with a consistent
type per message, skips `IGNORE` packets, and enforces a
`max_message_bytes` cap (default 64 MiB). Any assembly failure
clears its state and poisons it.

Handshake payloads:

- `encode_prelogin`/`decode_prelogin` — options `VERSION`
  (0x00), `ENCRYPTION` (0x01), `INSTOPT` (0x02), `THREADID`
  (0x03), `MARS` (0x04), terminator `0xFF`.
- `encode_login` — TDS 7.4 LOGIN7 (`0x74000004`; fails
  `InvalidConfig` when fields would overflow the u16
  offset/length table): packet size,
  option/type flags, timezone 0, LCID 0x0409, UTF-16LE
  HostName/UserName/Password/AppName/ServerName/Database,
  the 6-byte ClientID slot, and `cbSSPILong`. The password is
  obfuscated by `obfuscate_password` (UTF-16LE, nibble-swap,
  XOR 0xA5; `deobfuscate_password` reverses it) — reversible by
  design, as in every TDS client.

Statements:

- `encode_sql_batch(sql, tx)` — `SQL_BATCH` (0x01): the
  `ALL_HEADERS` TransactionDescriptor block (total 22, header
  length 18, type 2, 8-byte descriptor, outstanding count 1)
  followed by UTF-16LE SQL.
- `encode_rpc_executesql(sql, params, tx)` — `RPC_REQUEST`
  (0x03) invoking `sp_executesql` (proc id 10): `@statement`
  as `NVARCHAR(MAX)`, and when params exist an `@params`
  declaration (`"@p1 BIGINT,@p2 NVARCHAR(MAX),..."`) plus one
  `@p1..@pN` parameter per `TdsValue` — `Null` as PLP NULL
  `NVARCHAR(MAX)` (binding `Null` into non-text columns such as
  `VARBINARY`/`INT` fails server-side: there is no typed-null
  variant, so use `CAST(NULL AS ...)` in SQL for those), `Bool`
  as `BITN`, `Int` as `INTN` (8-byte BIGINT), `Float` as `FLTN`
  (8-byte FLOAT; non-finite values fail `TypeMismatch` locally),
  `Text` as `NVARCHAR(MAX)` PLP, `Blob` as `VARBINARY(MAX)` PLP.
  More than 2100 parameters fails `InvalidConfig`.

Token stream (`TokenStream` / `parse_tokens`): `COLMETADATA`
(0x81, fixed- and variable-length types including PLP `MAX`
types and decimal precision/scale; temporal fractional-seconds
scale is carried in `scale`), `ROW` (0xD1) and `NBCROW` (0xD2,
LSB-first null bitmap; either before any `COLMETADATA` is a
protocol error), `DONE`/`DONEPROC`/`DONEINPROC` (status,
cur_cmd, u64 row count), `ERROR` (0xAA) and `INFO` (0xAB),
`ENVCHANGE` (0xE3 — database, packet size, the
begin/commit/rollback/defect transaction descriptor kind 12,
and routing kind 20 which poisons the connection for
reconnect; bodies are length-bounded), `LOGINACK` (0xAD),
`RETURNSTATUS` (0x79), `RETURNVALUE` (0xAC), `ORDER` (0xA9),
and the correctly-framed skipped tokens `FEATUREEXTACK`
(0xAE, repeated entries to 0xFF), `FEDAUTHINFO` (0xEE, u32
length), `SESSIONSTATE` (0xE4, u32 length), and `SSPI` (0xED,
u16 length). `ALTMETADATA` (0x88) and `ALTROW` (0xD3) fail
`Protocol` rather than being mis-parsed. Value decoding widens
every integer width to `TdsValue.Int`, `BIT`/`BITN` to `Bool`,
float4/float8 to `Float`, character types to `Text`
(single-byte types decode strict UTF-8 else Windows-1252),
decimal/numeric and `MONEY`/`SMALLMONEY` to exact decimal
`Text` (never via `f64`), `DATE`/`TIME`/`DATETIME2`/
`DATETIMEOFFSET` (wire UTC, rendered local) and `datetime` to
ISO-8601 `Text` (ticks rounded to the nearest millisecond,
years zero-padded to four digits), GUIDs to dashed-hex `Text`,
and binary types to `Blob`.

## Live connection

```blood
provide { std.sys.Host } {
    let cfg = neotales.mssql.MssqlConfig
        .for_database("sa", "127.0.0.1", 1433u64, "master")
        .with_password("BloodTest123!")
    let conn = neotales.mssql.MssqlConnection.connect(cfg)?

    let rows = conn.query_simple("SELECT 1 AS one")?
    assert rows[0].clone().get_i64("one")? == 1i64

    conn.execute("INSERT INTO items (id, name) VALUES (@p1, @p2)",
        [neotales.mssql.TdsValue.int(1i64), neotales.mssql.TdsValue.text("widget")])?
    let found = conn.query("SELECT name FROM items WHERE id = @p1",
        [neotales.mssql.TdsValue.int(1i64)])?
    assert found[0].clone().get_str("name")? == "widget"

    conn.begin()?
    conn.execute_simple("INSERT INTO items (id, name) VALUES (2, 'ghost')")?
    conn.rollback()?

    let tag = try {
        conn.query_simple("SELECT * FROM nonexistent_table")?
        "ran"
    } catch {
        neotales.mssql.MssqlError.Server { number, .. } => "server:${number}",
        _ => ?,
    }
    assert tag == "server:208"
    conn.close()
}
```

`MssqlConnection` keeps the socket as a raw descriptor integer
(like `PgConnection`), tracks the negotiated packet size, the
current database, the server `spid`, and the active transaction
descriptor (`transaction_descriptor()`, a `u64` whose
little-endian bytes are the 8-byte descriptor; 0 outside a
transaction). Connect and every send/receive are bounded by
`connect_timeout_ms` / `io_timeout_ms` (non-blocking socket +
monotonic deadline; never unbounded), and any I/O, timeout, or
protocol failure poisons the connection (`is_poisoned()`) —
poisoned connections refuse further statements. The retained
password copy is zeroized immediately after `LOGIN7` encoding
(and in `close()`), so `config()` on a live connection reports
an empty password. Every `SQL_BATCH`/`RPC_REQUEST` carries
that descriptor, so `begin()`/`commit()`/`rollback()` (plain
`BEGIN TRANSACTION` etc.) bracket later statements correctly;
a failed begin/commit/rollback poisons the connection because
the descriptor state is then unknown. `run(sql, params)`
returns the full `MssqlResult`; empty params take the
`SQL_BATCH` path, non-empty params go through `sp_executesql`.
`rows_affected` sums (saturating) the row counts of
`DONE`-family tokens carrying the count bit. A server `ERROR`
surfaces as `MssqlError.Server { number, state, severity,
message }` only after the response drains to its final `DONE`,
so the same connection stays usable after a SQL mistake;
`DONE_ERROR`/`DONE_SRVERROR` without an `ERROR` token likewise
fail, and `DONE_ATTN` poisons. `close()` zeroizes and simply
closes TCP (TDS has no goodbye packet); it is idempotent.

## Connection pool (`MssqlPool`)

```blood
provide { std.sys.Host } {
    let cfg = neotales.mssql.MssqlConfig
        .for_database("sa", "127.0.0.1", 1433u64, "master")
        .with_password("BloodTest123!")
    let pool = neotales.mssql.MssqlPool.new(
        neotales.mssql.MssqlPoolConfig.new(cfg).with_max_size(2u64))?

    let conn = pool.acquire()?
    assert conn.query_simple("SELECT 1 AS one")?[0].clone().get_i64("one")? == 1i64
    pool.release(move conn)

    // Re-acquire reuses the released connection (validated with
    // SELECT 1 first); a checkout beyond max_size fails with
    // Connection("pool exhausted") instead of blocking.
    let reused = pool.acquire()?
    pool.release(move reused)
    pool.close_all()
}
```

The pool mirrors `PgPool`: idle connections in a `Vec` plus an
in-use counter, single-owner. `MssqlPoolConfig.new(conn)`
defaults to `max_size: 4` and `validate_on_acquire: true`;
`MssqlPool.new` rejects `max_size: 0` with `InvalidConfig`.
`release` pools only a healthy connection: a foreign release
(`in_use == 0`), a closed or poisoned connection, a connection
still inside a transaction, or one over idle capacity is
closed instead of pooled (never an `in_use` underflow, never a
leaked open transaction). `close_all` closes every idle
connection.

## Errors

`MssqlError` variants: `InvalidConfig`, `Connection`,
`Protocol`, `Server { number, state, severity, message }`,
`TypeMismatch`, `NotFound` — with `describe()`/`kind()`
helpers in the `neotales.db` style. No locally raised message
ever contains the password, the URL, or SQL text.

## Tests

```sh
blood test lib/mssql
```

Unit tests pin URL/config validation (fragments, IPv6 forms,
strict booleans/UTF-8, overrides, NUL/length limits, timeouts),
the loopback plaintext policy and credential zeroization,
packet framing/splitting/reassembly (type/cap/poison rules),
the password-obfuscation known answer, PRELOGIN fail-closed
encryption decoding, LOGIN7/SQL_BATCH/RPC encodings and their
overflow bounds, token-stream decoding (COLMETADATA, ROW,
NBCROW, DONE-family, ERROR/INFO, ENVCHANGE incl. kinds 12/20,
LOGINACK, RETURNSTATUS, ORDER, FEATUREEXTACK/FEDAUTHINFO/
SESSIONSTATE/SSPI framing, ALTMETADATA/ALTROW rejection,
row-without-metadata and truncated-body rejection), exact
decimal/money rendering, CP1252 fallback, GUID/PLP decoding,
ISO temporal decoding and datetime tick rounding, pool
release discard rules, and positional row access. The live
suite (`src/mssql_live_tests.blood`) starts one
`mcr.microsoft.com/mssql/server:2022-latest` container via
`neotales.test_containers_lite.mssql_request` — gated on
`is_available()`, always `defer container.stop()` — and over
that single container round-trips every `TdsValue` type,
verifies exact decimal/money and ISO temporal values against
the server, transaction commit/rollback visibility and
descriptor tracking, server-error recovery (208) and
duplicate-key (2627) failures, password zeroization after
handshake, pool reuse/exhaustion, and in-transaction pool
release, end-to-end.
