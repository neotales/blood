# lib/db — deferred backends

Implemented today: **SQLite** (`lib/db/sqlite/`, pure-Blood engine)
and **PostgreSQL** (`lib/db/postgres/`, wire codec + SCRAM helpers)
over the shared API in `lib/db/api/` (`neotales.db`).

Deferred, in the order they are expected to land. Each is a new
provider package plus one `Dialect` variant in `neotales.db`
(see the `TODO` note on `Dialect` in `lib/db/api/src/types.blood`);
no existing variant changes meaning.

## Turso (libSQL) — `lib/db/turso`

- Turso/libSQL speaks an evolution of the SQLite dialect, so the
  placeholder (`?`) and identifier rules carry over unchanged.
- Deferred because the pure-Blood in-process engine in
  `lib/db/sqlite/` has no libSQL wire/HTTP transport yet, and a
  Turso package should not silently pretend to be plain SQLite.
- When it lands: `neotales.db.turso` with `TursoConfig`/`TursoUrl`
  (`libsql://…` / `wss://…`), an Hrana-style frame codec over
  `std.sys.Net`, and migration helpers reusing
  `neotales.db.MigrationRunner`.

## Cloudflare D1 — `lib/db/d1`

- D1 is SQLite-flavoured SQL over an HTTP API, with Wasm-target
  session limits in the Rust reference (`rs-db` notes D1 supports
  explicit uncertain writes on wasm, not isolated DBAPI sessions).
- Deferred because there is no HTTP client surface in this
  workspace's pure-Blood packages yet, and D1's session/uncertainty
  semantics need a deliberate design rather than a transliteration.
- When it lands: `neotales.db.d1` with `D1Config` (account,
  database id, bearer token — always redacted in `describe()`),
  `?` placeholders, and batch execution. The `Db` service shape
  already fits.

## Microsoft SQL Server (`mssql`) — `lib/db/mssql`

- TDS wire protocol, `@p1`-style parameters, and bracket-quoted
  identifiers differ enough from the current two dialects that it
  needs its own placeholder/quoting rules in `Dialect`.
- Deferred until the SQL Server dialect surface (placeholder
  style, `TOP` vs `LIMIT`, identity columns, `OUTPUT` clause) is
  designed against the `rs-db` mssql renderer.
- When it lands: `neotales.db.mssql` with `MssqlConfig`/`MssqlUrl`,
  a sans-I/O TDS codec, and migration helpers.

## MySQL / MariaDB (`mysql`) — `lib/db/mysql`

- MySQL wire protocol with `?` placeholders but backtick-quoted
  identifiers and dialect differences (`ON DUPLICATE KEY UPDATE`,
  `AUTO_INCREMENT`, `ENGINE=InnoDB` in DDL).
- Deferred for the same reason as MSSQL: quoting and DDL rules
  must be designed, not assumed to match SQLite/PostgreSQL.
- When it lands: `neotales.db.mysql` with `MysqlConfig`/`MysqlUrl`
  (password redacted everywhere), a sans-I/O MySQL wire codec
  (handshake, `COM_QUERY`, prepared statements), and migration
  helpers shared with a future MariaDB package.
