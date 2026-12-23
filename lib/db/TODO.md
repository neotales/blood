# lib/db — implemented backends and deferred work

Implemented today over the shared API in `lib/db/api/`
(`neotales.db`):

| Engine | Standalone core package | `neotales.db` adapter |
| --- | --- | --- |
| SQLite | — (pure-Blood engine via `bsqlite`) | `lib/db/sqlite/` (`neotales.db.sqlite`) |
| PostgreSQL | — (wire codec + SCRAM helpers in the adapter) | `lib/db/postgres/` (`neotales.db.postgres`) |
| MySQL | `lib/mysql/` (`neotales.mysql`) | `lib/db/mysql/` (`neotales.db.mysql`) |
| Microsoft SQL Server | `lib/mssql/` (`neotales.mssql`) | `lib/db/mssql/` (`neotales.db.mssql`) |
| Cloudflare D1 | `lib/d1/` (`neotales.d1`) | `lib/db/d1/` (`neotales.db.d1`) |
| libSQL (Turso) | `lib/libsql/` (`neotales.libsql`) | `lib/db/libsql/` (`neotales.db.libsql`) |
| ClickHouse | `lib/clickhouse/` (`neotales.clickhouse`) | `lib/db/clickhouse/` (`neotales.db.clickhouse`) |

So SQLite, PostgreSQL, MySQL, MSSQL, D1, libSQL, and ClickHouse are
all implemented: MySQL, MSSQL, D1, libSQL, and ClickHouse as
standalone core packages (`lib/{mysql,mssql,d1,libsql,clickhouse}`)
plus `neotales.db` adapters
(`lib/db/{sqlite,postgres,mysql,mssql,d1,libsql,clickhouse}`), with
SQLite and PostgreSQL living in their `lib/db/…` adapter packages.
The libSQL dialect variant is `Dialect.Libsql`, rendered `"libsql"`
(`"turso"` and `"libturso"` remain `Dialect.from_name` aliases).

## MariaDB — future work

- There is no dedicated MariaDB package or `Dialect` variant.
  `Dialect.from_name("mariadb")` currently aliases to `Dialect.Mysql`,
  and MariaDB servers are reached (where compatible) through the
  MySQL core (`lib/mysql/`) and adapter (`lib/db/mysql/`).
- A dedicated MariaDB package would be needed only for dialects'
  differences that the MySQL wire/dialect surface cannot express;
  until then MariaDB remains an alias, not a separate backend.

## TLS — future work

- Blood has no TLS transport (`tls.io`) wired yet, so the network
  backends speak plaintext only and TLS endpoints fail closed at
  client construction instead of being silently downgraded —
  see each core package's README (for example `neotales.mysql`,
  `neotales.mssql`, `neotales.d1`, `neotales.libsql`,
  `neotales.clickhouse`).
- When `tls.io` lands, TLS support should be added in the core
  packages and inherited by the `neotales.db` adapters, keeping the
  fail-closed behaviour for anything still unsupported.

## Embedded replicas (libSQL) — future work

- `neotales.libsql` implements only the Hrana HTTP pipeline against
  a server (`http://` endpoints). Embedded replicas — a local
  SQLite file, replication log, or read-your-writes replica state —
  are not implemented; every statement goes to the server.
- See the Hrana HTTP vs WebSocket / replicas / TLS discussion in
  `lib/libsql/README.md`.
