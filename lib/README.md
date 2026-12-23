# Libraries (`lib/**`)

Workspace member packages in `neotales/blood`. The root
[`workspace.blood`](../workspace.blood) declares `members: ["lib/**"]`, so
every directory under `lib/` with a `package.blood` — including nested
platform groups such as `lib/os/env` — is a workspace member. Each package
declares a `neotales.*` name in `package.blood` and the matching dotted
`namespace` in its sources.

| Package | Path | Deps | Description |
| --- | --- | --- | --- |
| `neotales.args` | [`lib/args`](args/README.md) | none | CLI argument parsing and editing |
| `neotales.asn1` | [`lib/asn1`](asn1/README.md) | none | Strict DER and PEM |
| `neotales.age` | [`lib/age`](age/README.md) | neotales.crypto | age-encryption v1 file format with X25519, scrypt, and SSH recipients |
| `neotales.audit` | [`lib/audit`](audit/README.md) | neotales.db, neotales.uuid, neotales.retry | Tamper-evident SHA-256 hash-chained audit pipeline, privacy redaction, and multi-dialect DB sink |
| `neotales.audit.web` | [`lib/audit/web`](audit/web/README.md) | neotales.audit, neotales.web, neotales.uuid, http | HTTP audit bridge (`WebAuditHook`, `record_http_audit`, tenant-scoped `GET /audit` endpoint) |
| `neotales.auth` | [`lib/auth`](auth/README.md) | neotales.db, neotales.crypto, neotales.uuid, jwt | Tenant-scoped auth (Argon2id/PBKDF2, BLAKE3 tokens/API keys, TOTP/HOTP MFA, RBAC, offline JWT/JWKS, multi-dialect DB store) |
| `neotales.auth.oidc` | [`lib/auth/oidc`](auth/oidc/README.md) | neotales.auth, neotales.crypto, neotales.uuid, jwt, http, cache | OIDC/OAuth2 IdP (PKCE S256, PAR, refresh rotation, device grant, DCR) and RP/social client with JWK/JWKS rotation |
| `neotales.auth.web` | [`lib/auth/web`](auth/web/README.md) | neotales.auth, neotales.web, neotales.audit, neotales.uuid, http | HTTP auth guards, cookie CSRF, RBAC middleware, `VaelxAuditHook` bridge, and relocatable auth/admin routes |
| `neotales.aws.auth` | [`lib/aws/auth`](aws/auth/README.md) | neotales.crypto, neotales.os.env | AWS SigV4 signing, HTTP client, and credential providers and chain |
| `neotales.aws.s3` | [`lib/aws/s3`](aws/s3/README.md) | neotales.aws.auth, neotales.crypto | S3 buckets and objects, multipart upload, copy, batch delete, and presigned URLs |
| `neotales.azure.auth` | [`lib/azure/auth`](azure/auth/README.md) | neotales.crypto, neotales.os.env, neotales.exec | Azure Entra ID token acquisition (client secret/certificate, workload and managed identity, Azure CLI) with caching |
| `neotales.clickhouse` | [`lib/clickhouse`](clickhouse/README.md) | none | Standalone ClickHouse HTTP client (JSONCompact/JSONEachRow codec, TCP and pluggable transport) |
| `neotales.config` | [`lib/config`](config/README.md) | neotales.os.env, neotales.dotenv, neotales.keepass, neotales.vaults | Layered configuration loader (JSON/JSONC, dotenv, INI, env, KeePass, Vaults) with interpolation and secret redaction |
| `neotales.config.web` | [`lib/config/web`](config/web/README.md) | neotales.config, neotales.web, http | Web config bridge (`neotales.config.Config` -> `neotales.web.WebConfig`), `AppConfig` layer, and non-secret `/config/snapshot` route |
| `neotales.d1` | [`lib/d1`](d1/README.md) | none | Standalone Cloudflare D1 HTTP API v4 client and codec |
| `neotales.crypto` | [`lib/crypto`](crypto/README.md) | none | AES, PBKDF2, ECDSA, RSA, and ML-DSA |
| `neotales.db` | [`lib/db/api`](db/api/README.md) | none | Unified database values, queries, transactions, pools, and service API |
| `neotales.db.postgres` | [`lib/db/postgres`](db/postgres/README.md) | neotales.db, neotales.crypto | PostgreSQL v3 wire-protocol client |
| `neotales.db.sqlite` | [`lib/db/sqlite`](db/sqlite/README.md) | neotales.db, bsqlite | Pure-Blood SQLite 3 backend via `bsqlite`, supporting real `.db` files and `:memory:`, WAL, and transactions |
| `neotales.db.clickhouse` | [`lib/db/clickhouse`](db/clickhouse/README.md) | neotales.db, neotales.clickhouse | `neotales.db` adapter for ClickHouse over `neotales.clickhouse` |
| `neotales.db.d1` | [`lib/db/d1`](db/d1/README.md) | neotales.db, neotales.d1 | `neotales.db` adapter for Cloudflare D1 over `neotales.d1` |
| `neotales.db.libsql` | [`lib/db/libsql`](db/libsql/README.md) | neotales.db, neotales.libsql | `neotales.db` adapter for libSQL/Turso over `neotales.libsql` (Hrana HTTP) |
| `neotales.db.mssql` | [`lib/db/mssql`](db/mssql/README.md) | neotales.db, neotales.mssql | `neotales.db` adapter for SQL Server over `neotales.mssql` (TDS 7.4) |
| `neotales.db.mysql` | [`lib/db/mysql`](db/mysql/README.md) | neotales.db, neotales.mysql | `neotales.db` adapter for MySQL over `neotales.mysql` |
| `neotales.libsql` | [`lib/libsql`](libsql/README.md) | none | Standalone libSQL/Turso Hrana v2/v3 HTTP client and codec |
| `neotales.mssql` | [`lib/mssql`](mssql/README.md) | neotales.crypto | Standalone SQL Server TDS 7.4 client, codec, and connection pool |
| `neotales.mysql` | [`lib/mysql`](mysql/README.md) | neotales.crypto | Standalone MySQL 8+ wire-protocol client and connection pool |
| `neotales.notifications` | [`lib/notifications`](notifications/README.md) | http, log, neotales.retry, neotales.resilience, neotales.uuid | Multi-sink alerting router (Webhook/HMAC, Slack, Discord, Teams, Gotify, ntfy, SMS, Email seam) with SSRF policy and dedupe |
| `neotales.docker` | [`lib/docker/engine`](docker/engine/README.md) | none (FFI) | Docker Engine API models and mockable service |
| `neotales.docker.bake` | [`lib/docker/bake`](docker/bake/README.md) | none | Docker Bake parsing and build plans |
| `neotales.docker.buildkit` | [`lib/docker/buildkit`](docker/buildkit/README.md) | none | BuildKit solve contract and fixture |
| `neotales.docker.compose` | [`lib/docker/compose`](docker/compose/README.md) | neotales.os.env | Compose v2 builders and parsers |
| `neotales.docker.oci` | [`lib/docker/oci`](docker/oci/README.md) | none | OCI image references, digests, and registry policy |
| `neotales.dotenv` | [`lib/dotenv`](dotenv/README.md) | none | Parse, edit, diagnose, and render dotenv documents |
| `neotales.exec` | [`lib/exec`](exec/README.md) | neotales.args | Run commands and find executables |
| `neotales.exec_script` | [`lib/exec_script`](exec_script/README.md) | neotales.args, neotales.dotenv, neotales.os.env, neotales.exec | Constrained shell-like script language |
| `neotales.gotmpl` | [`lib/gotmpl`](gotmpl/README.md) | none | Go template lexer, parser, and renderer |
| `neotales.gcp.auth` | [`lib/gcp/auth`](gcp/auth/) | neotales.crypto, neotales.os.env, neotales.exec | Google Cloud auth (service-account and authorized-user, ADC, metadata server, `gcloud` CLI) with token caching |
| `neotales.keepass` | [`lib/keepass`](keepass/README.md) | neotales.crypto | KeePass KDBX 3/4 database read/write, XML, entry CRUD, and TOTP/HOTP |
| `neotales.ospm` | [`lib/ospm/facade`](ospm/facade/README.md) | neotales.ospm.core, neotales.ospm.linux, neotales.ospm.unix, neotales.ospm.windows, neotales.ospm.lang_tools, neotales.ospm.archives, neotales.exec | Unified manager facade and host detection |
| `neotales.ospm.archives` | [`lib/ospm/archives`](ospm/archives/README.md) | neotales.ospm.core, neotales.exec | Verified archives and release recipes |
| `neotales.ospm.core` | [`lib/ospm/core`](ospm/core/README.md) | none | Validated package-manager types and shared errors |
| `neotales.ospm.lang_tools` | [`lib/ospm/lang_tools`](ospm/lang_tools/README.md) | neotales.ospm.core, neotales.exec | Language tool managers |
| `neotales.ospm.linux` | [`lib/ospm/linux`](ospm/linux/README.md) | neotales.ospm.core, neotales.exec | Linux system package managers |
| `neotales.ospm.unix` | [`lib/ospm/unix`](ospm/unix/README.md) | neotales.ospm.core, neotales.exec | Unix and BSD package managers |
| `neotales.ospm.windows` | [`lib/ospm/windows`](ospm/windows/README.md) | neotales.ospm.core, neotales.exec | Windows package managers and installers |
| `neotales.os` | [`lib/os/elevated`](os/elevated/README.md) | none (FFI) | Process elevation |
| `neotales.os.env` | [`lib/os/env`](os/env/README.md) | none | Environment and PATH management |
| `neotales.os.keyring` | [`lib/os/keyring`](os/keyring/README.md) | neotales.win.cred, neotales.linux.libsecret, neotales.darwin.keychain (FFI) | Cross-platform keyring |
| `neotales.os.user` | [`lib/os/user`](os/user/README.md) | none (FFI) | User and group lookups |
| `neotales.run_script` | [`lib/run_script`](run_script/README.md) | neotales.exec | Runtime commands and temporary scripts |
| `neotales.sprig` | [`lib/sprig`](sprig/README.md) | neotales.gotmpl, semver, regex | Sprig-compatible template helpers |
| `neotales.ssh` | [`lib/ssh`](ssh/README.md) | neotales.crypto, neotales.asn1 | SSH-2, channels, SFTP, and SCP |
| `neotales.test_containers_lite` | [`lib/test_containers_lite`](test_containers_lite/README.md) | neotales.exec | Lightweight Docker CLI integration-test containers |
| `neotales.vaults` | [`lib/vaults`](vaults/README.md) | neotales.crypto, neotales.age, neotales.keepass, neotales.os.keyring, neotales.db, neotales.db.sqlite, neotales.aws.auth, neotales.azure.auth, neotales.gcp.auth, neotales.os.env | Unified secrets API over twelve backends (age/KeePass/local files, OS keyring, and AWS/Azure/GCP/Vault managers) |
| `neotales.web` | [`lib/web`](web/README.md) | http, ratelimit, cache, log, otel, metrics, schedule, neotales.retry, neotales.resilience, neotales.uuid | Blood-idiomatic web framework over `http.Exchange` with middleware, sessions/CSRF, static/SPA, health/metrics, and Inertia.js v1/v2 |
| `neotales.x509` | [`lib/x509`](x509/README.md) | neotales.asn1, neotales.crypto | Certificates, CSRs, CRLs, and key containers |
| `neotales.darwin.keychain` | [`lib/darwin/keychain`](darwin/keychain/README.md) | none (FFI) | macOS Keychain access |
| `neotales.linux.libsecret` | [`lib/linux/libsecret`](linux/libsecret/README.md) | none (FFI) | Linux Secret Service access |
| `neotales.win.accounts` | [`lib/win/accounts`](win/accounts/README.md) | none (FFI) | Windows local users and groups |
| `neotales.win.acl` | [`lib/win/acl`](win/acl/README.md) | none (FFI) | Windows filesystem ACL management |
| `neotales.win.cred` | [`lib/win/cred`](win/cred/README.md) | none (FFI) | Windows Credential Manager |
| `neotales.win.reg` | [`lib/win/reg`](win/reg/README.md) | none (FFI) | Windows Registry |
| `neotales.win.scheduler` | [`lib/win/scheduler`](win/scheduler/README.md) | neotales.exec | Windows Task Scheduler |
| `neotales.win.service` | [`lib/win/service`](win/service/README.md) | none (FFI) | Windows Service Control Manager |

> **Pre-alpha notice:** `neotales.crypto` and `neotales.x509` (along with Blood's own `std.crypto`) are unaudited and not constant-time — do not use them in production.

## Quick start

From a Blood project, add a package with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/args
```

The dependency entry is `Dep { name: "neotales.args" }`; then use the
`neotales.args` namespace. See [args](args/README.md) for parsing, quoting,
and command-argument examples.

## Test inventory

Test counts below are the tests `blood test --list` reports for each
package; `blood test` remains the authoritative workspace test command
(1093 tests across 56 packages).

| Package | Tests | Focus |
| --- | ---: | --- |
| [`neotales.args`](args/README.md) | 33 | CLI argument parsing and editing |
| [`neotales.asn1`](asn1/README.md) | 11 | Strict DER and PEM |
| [`neotales.age`](age/README.md) | 31 | age-encryption v1 file format with X25519, scrypt, and SSH recipients |
| [`neotales.aws.auth`](aws/auth/README.md) | 23 | AWS SigV4 signing, HTTP client, and credential providers and chain |
| [`neotales.aws.s3`](aws/s3/README.md) | 20 | S3 buckets and objects, multipart upload, copy, batch delete, and presigned URLs |
| [`neotales.azure.auth`](azure/auth/README.md) | 25 | Azure Entra ID token acquisition (client secret/certificate, workload and managed identity, Azure CLI) with caching |
| [`neotales.clickhouse`](clickhouse/README.md) | 22 | Standalone ClickHouse HTTP client (JSONCompact/JSONEachRow codec, TCP and pluggable transport) |
| [`neotales.d1`](d1/README.md) | 21 | Standalone Cloudflare D1 HTTP API v4 client and codec |
| [`neotales.crypto`](crypto/README.md) | 41 | AES, PBKDF2, ECDSA, RSA, and ML-DSA |
| [`neotales.db`](db/api/README.md) | 22 | Unified database values, queries, transactions, pools, and service API |
| [`neotales.db.postgres`](db/postgres/README.md) | 18 | PostgreSQL v3 wire-protocol client, TCP client, and live container tests |
| [`neotales.db.sqlite`](db/sqlite/README.md) | 13 | Pure-Blood SQLite 3 backend via `bsqlite`, supporting real `.db` files and `:memory:`, WAL, and transactions |
| [`neotales.db.clickhouse`](db/clickhouse/README.md) | 11 | `neotales.db` adapter for ClickHouse over `neotales.clickhouse` |
| [`neotales.db.d1`](db/d1/README.md) | 8 | `neotales.db` adapter for Cloudflare D1 over `neotales.d1` |
| [`neotales.db.libsql`](db/libsql/README.md) | 8 | `neotales.db` adapter for libSQL/Turso over `neotales.libsql` (Hrana HTTP) |
| [`neotales.db.mssql`](db/mssql/README.md) | 8 | `neotales.db` adapter for SQL Server over `neotales.mssql` (TDS 7.4) |
| [`neotales.db.mysql`](db/mysql/README.md) | 7 | `neotales.db` adapter for MySQL over `neotales.mysql` |
| [`neotales.libsql`](libsql/README.md) | 15 | Standalone libSQL/Turso Hrana v2/v3 HTTP client and codec |
| [`neotales.mssql`](mssql/README.md) | 14 | Standalone SQL Server TDS 7.4 client, codec, and connection pool |
| [`neotales.mysql`](mysql/README.md) | 18 | Standalone MySQL 8+ wire-protocol client and connection pool |
| [`neotales.docker`](docker/engine/README.md) | 18 | Docker Engine API, stream demux, and live container tests |
| [`neotales.docker.bake`](docker/bake/README.md) | 22 | Docker Bake parsing and build plans |
| [`neotales.docker.buildkit`](docker/buildkit/README.md) | 22 | BuildKit solve contract and fixture |
| [`neotales.docker.compose`](docker/compose/README.md) | 26 | Compose v2 builders, multi-file merge, env files, and profiles |
| [`neotales.docker.oci`](docker/oci/README.md) | 22 | OCI image references, digests, and registry policy |
| [`neotales.dotenv`](dotenv/README.md) | 43 | Parse, edit, diagnose, and render dotenv documents |
| [`neotales.exec`](exec/README.md) | 29 | Run commands and find executables |
| [`neotales.exec_script`](exec_script/README.md) | 24 | Constrained shell-like script language |
| [`neotales.gotmpl`](gotmpl/README.md) | 30 | Go template lexer, parser, and renderer |
| `neotales.gcp.auth` | 23 | Google Cloud auth (service-account and authorized-user, ADC, metadata server, `gcloud` CLI) with token caching |
| [`neotales.keepass`](keepass/README.md) | 23 | KeePass KDBX 3/4 database read/write, XML, entry CRUD, and TOTP/HOTP |
| [`neotales.ospm`](ospm/facade/README.md) | 10 | Unified manager facade and host detection |
| [`neotales.ospm.archives`](ospm/archives/README.md) | 21 | Verified archives, safe extraction commands, and release recipes |
| [`neotales.ospm.core`](ospm/core/README.md) | 23 | Validated package-manager types and shared errors |
| [`neotales.ospm.lang_tools`](ospm/lang_tools/README.md) | 12 | Language tool managers |
| [`neotales.ospm.linux`](ospm/linux/README.md) | 14 | Linux system package managers |
| [`neotales.ospm.unix`](ospm/unix/README.md) | 9 | Unix and BSD package managers |
| [`neotales.ospm.windows`](ospm/windows/README.md) | 9 | Windows package managers and installers |
| [`neotales.os`](os/elevated/README.md) | 8 | Process elevation |
| [`neotales.os.env`](os/env/README.md) | 63 | Environment and PATH management |
| [`neotales.os.keyring`](os/keyring/README.md) | 16 | Cross-platform keyring |
| [`neotales.os.user`](os/user/README.md) | 7 | User and group lookups |
| [`neotales.run_script`](run_script/README.md) | 23 | Runtime commands and temporary scripts |
| [`neotales.sprig`](sprig/README.md) | 30 | Sprig-compatible template helpers |
| [`neotales.ssh`](ssh/README.md) | 32 | Wire-compatible SSH-2, TCP client, channels, SFTP, and SCP |
| [`neotales.test_containers_lite`](test_containers_lite/README.md) | 13 | Docker CLI test-container harness |
| [`neotales.vaults`](vaults/README.md) | 33 | Unified secrets API over twelve backends (age/KeePass/local files, OS keyring, and AWS/Azure/GCP/Vault managers) |
| [`neotales.x509`](x509/README.md) | 22 | Certificates, CSRs, CRLs, and key containers |
| [`neotales.darwin.keychain`](darwin/keychain/README.md) | 14 | macOS Keychain access |
| [`neotales.linux.libsecret`](linux/libsecret/README.md) | 12 | Linux Secret Service access |
| [`neotales.win.accounts`](win/accounts/README.md) | 10 | Windows local users and groups |
| [`neotales.win.acl`](win/acl/README.md) | 15 | Windows filesystem ACL management |
| [`neotales.win.cred`](win/cred/README.md) | 13 | Windows Credential Manager |
| [`neotales.win.reg`](win/reg/README.md) | 10 | Windows Registry |
| [`neotales.win.scheduler`](win/scheduler/README.md) | 14 | Windows Task Scheduler |
| [`neotales.win.service`](win/service/README.md) | 9 | Windows Service Control Manager |

## Adding a new library

```sh
blood new lib/<name> --lib        # or a nested path, e.g. lib/os/<name>
blood check
blood test
blood lint
```

Name the new package `neotales.<...>` and declare the matching dotted
namespace in its sources.

## Consuming from another Blood project

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/<name>
```
