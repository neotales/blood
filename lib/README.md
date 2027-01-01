# Blood libraries

Packages in this directory are members of the [`neotales/blood`](../README.md) Blood workspace. Each package declares its `neotales.*` name in `package.blood` and provides its public API in the matching namespace.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

Add a package from the repository at a tag:

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/args --name neotales.args
```

Replace `lib/args` with the path in the table. Packages that use FFI require `allow_ffi: true` in the consuming dependency declaration. Packages with capability requirements declare them in their manifests.

## What you can do

**Choose a package.** Browse the 87 linked READMEs to find its API and a package-specific example. 🧭

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/env --name neotales.os.env
```

## Packages

| Package | Path | Description |
| --- | --- | --- |
| [`neotales.age`](age/README.md) | `age` | age-encryption v1 file format with X25519, scrypt, and SSH recipients |
| [`neotales.amqp`](amqp/README.md) | `amqp` | AMQP 0-9-1 client, frame codec, and channel operations |
| [`neotales.args`](args/README.md) | `args` | CLI argument parsing and editing |
| [`neotales.asn1`](asn1/README.md) | `asn1` | Strict DER and PEM |
| [`neotales.audit`](audit/README.md) | `audit` | Tamper-evident SHA-256 hash-chained audit pipeline, privacy redaction, and multi-dialect DB sink |
| [`neotales.audit.web`](audit/web/README.md) | `audit/web` | HTTP audit bridge (`WebAuditHook`, `record_http_audit`, tenant-scoped `GET /audit` endpoint) |
| [`neotales.auth`](auth/README.md) | `auth` | Tenant-scoped auth (Argon2id/PBKDF2, BLAKE3 tokens/API keys, TOTP/HOTP MFA, RBAC, offline JWT/JWKS, multi-dialect DB store) |
| [`neotales.auth.oidc`](auth/oidc/README.md) | `auth/oidc` | OIDC/OAuth2 IdP (PKCE S256, PAR, refresh rotation, device grant, DCR) and RP/social client with JWK/JWKS rotation |
| [`neotales.auth.web`](auth/web/README.md) | `auth/web` | HTTP auth guards, cookie CSRF, RBAC middleware, `VaelxAuditHook` bridge, and relocatable auth/admin routes |
| [`neotales.auth.webauthn`](auth/webauthn/README.md) | `auth/webauthn` | WebAuthn / Passkey registration (`none`, `packed`, `fido-u2f`, `apple`) and assertion verification with `signCount` anti-cloning |
| [`neotales.aws.auth`](aws/auth/README.md) | `aws/auth` | AWS SigV4 signing, HTTP client, and credential providers and chain |
| [`neotales.aws.s3`](aws/s3/README.md) | `aws/s3` | S3 buckets and objects, multipart upload, copy, batch delete, and presigned URLs |
| [`neotales.azure.auth`](azure/auth/README.md) | `azure/auth` | Azure Entra ID token acquisition (client secret/certificate, workload and managed identity, Azure CLI) with caching |
| [`neotales.cbor`](cbor/README.md) | `cbor` | Strict bounded RFC 8949 CBOR codec and RFC 9052/9053 `COSE_Key` decoder/encoder |
| [`neotales.clickhouse`](clickhouse/README.md) | `clickhouse` | Standalone ClickHouse HTTP client (JSONCompact/JSONEachRow codec, TCP and pluggable transport) |
| [`neotales.config`](config/README.md) | `config` | Layered configuration loader (JSON/JSONC, dotenv, INI, env, KeePass, Vaults) with interpolation and secret redaction |
| [`neotales.config.web`](config/web/README.md) | `config/web` | Web config bridge (`neotales.config.Config` -> `neotales.web.WebConfig`), `AppConfig` layer, and non-secret `/config/snapshot` route |
| [`neotales.crypto`](crypto/README.md) | `crypto` | AES, PBKDF2, scrypt, ECDSA, RSA, ML-DSA, ML-KEM, X-Wing, HPKE, Shamir, and HOTP/TOTP |
| [`neotales.crypto.aescbc`](crypto/aescbc/README.md) | `crypto/aescbc` | Single-shot PBKDF2 plus AES-CBC and encrypt-then-MAC binary envelopes, wire compatible with dn-crypto and js-crypto |
| [`neotales.crypto.aesgcm`](crypto/aesgcm/README.md) | `crypto/aesgcm` | Single-shot PBKDF2 plus AES-GCM binary envelopes, wire compatible with dn-crypto and js-crypto |
| [`neotales.crypto.awslc`](crypto/awslc/README.md) | `crypto/awslc` | Opt-in AWS-LC + Argon2 backend for `crypto.Crypto` (all 19 operations) over pinned `neotales/awslc@v5.19.0-1` archives (11 targets incl. musl and `windows-arm64`) |
| [`neotales.d1`](d1/README.md) | `d1` | Standalone Cloudflare D1 HTTP API v4 client and codec |
| [`neotales.darwin.keychain`](darwin/keychain/README.md) | `darwin/keychain` | macOS Keychain access |
| [`neotales.darwin.launchd`](darwin/launchd/README.md) | `darwin/launchd` | Build and inspect launchd service definitions on macOS |
| [`neotales.darwin.plist`](darwin/plist/README.md) | `darwin/plist` | Parse and render Apple property list data |
| [`neotales.db`](db/api/README.md) | `db/api` | Unified database values, queries, transactions, pools, and service API |
| [`neotales.db.clickhouse`](db/clickhouse/README.md) | `db/clickhouse` | `neotales.db` adapter for ClickHouse over `neotales.clickhouse` |
| [`neotales.db.d1`](db/d1/README.md) | `db/d1` | `neotales.db` adapter for Cloudflare D1 over `neotales.d1` |
| [`neotales.db.libsql`](db/libsql/README.md) | `db/libsql` | `neotales.db` adapter for libSQL/Turso over `neotales.libsql` (Hrana HTTP) |
| [`neotales.db.mssql`](db/mssql/README.md) | `db/mssql` | `neotales.db` adapter for SQL Server over `neotales.mssql` (TDS 7.4) |
| [`neotales.db.mysql`](db/mysql/README.md) | `db/mysql` | `neotales.db` adapter for MySQL over `neotales.mysql` |
| [`neotales.db.postgres`](db/postgres/README.md) | `db/postgres` | PostgreSQL v3 wire-protocol client |
| [`neotales.db.sqlite`](db/sqlite/README.md) | `db/sqlite` | Pure-Blood SQLite 3 backend via `bsqlite`, supporting real `.db` files and `:memory:`, WAL, and transactions |
| [`neotales.docker`](docker/engine/README.md) | `docker/engine` | Docker Engine API models and mockable service |
| [`neotales.docker.bake`](docker/bake/README.md) | `docker/bake` | Docker Bake parsing and build plans |
| [`neotales.docker.buildkit`](docker/buildkit/README.md) | `docker/buildkit` | BuildKit solve contract and fixture |
| [`neotales.docker.compose`](docker/compose/README.md) | `docker/compose` | Compose v2 builders and parsers |
| [`neotales.docker.oci`](docker/oci/README.md) | `docker/oci` | OCI image references, digests, and registry policy |
| [`neotales.dotenv`](dotenv/README.md) | `dotenv` | Parse, edit, diagnose, and render dotenv documents |
| [`neotales.exec`](exec/README.md) | `exec` | Run commands and find executables |
| [`neotales.exec_script`](exec_script/README.md) | `exec_script` | Constrained shell-like script language |
| [`neotales.gcp.auth`](gcp/auth/README.md) | `gcp/auth` | Google Cloud auth (service-account and authorized-user, ADC, metadata server, `gcloud` CLI) with token caching |
| [`neotales.gotmpl`](gotmpl/README.md) | `gotmpl` | Go template lexer, parser, and renderer |
| [`neotales.keepass`](keepass/README.md) | `keepass` | KeePass KDBX 3/4 database read/write, XML, entry CRUD, and TOTP/HOTP |
| [`neotales.ldap`](ldap/README.md) | `ldap` | Pure-Blood LDAPv3 BER wire client (Bind, Search, StartTLS, LDAPS) with RFC 4514/4515 escaping |
| [`neotales.libsql`](libsql/README.md) | `libsql` | Standalone libSQL/Turso Hrana v2/v3 HTTP client and codec |
| [`neotales.linux.keyring`](linux/keyring/README.md) | `linux/keyring` | Linux kernel key-retention service access |
| [`neotales.linux.libsecret`](linux/libsecret/README.md) | `linux/libsecret` | Linux Secret Service access |
| [`neotales.linux.mounts`](linux/mounts/README.md) | `linux/mounts` | Read and manage Linux mount information |
| [`neotales.linux.systemd`](linux/systemd/README.md) | `linux/systemd` | Encode systemd unit files and build sd_notify payloads |
| [`neotales.linux.users`](linux/users/README.md) | `linux/users` | Linux user and group operations |
| [`neotales.mssql`](mssql/README.md) | `mssql` | Standalone SQL Server TDS 7.4 client, codec, and connection pool |
| [`neotales.mysql`](mysql/README.md) | `mysql` | Standalone MySQL 8+ wire-protocol client and connection pool |
| [`neotales.nats`](nats/README.md) | `nats` | NATS protocol client and message handling |
| [`neotales.notifications`](notifications/README.md) | `notifications` | Multi-sink alerting router (Webhook/HMAC, Slack, Discord, Teams, Gotify, ntfy, SMS, Email seam) with SSRF policy and dedupe |
| [`neotales.os`](os/elevated/README.md) | `os/elevated` | Process elevation |
| [`neotales.os.env`](os/env/README.md) | `os/env` | Environment and PATH management |
| [`neotales.os.env.unsafe`](os/env_unsafe/README.md) | `os/env_unsafe` | Opt-in OS process-environment FFI (`unsafe_set_var`/`unsafe_unset_var`/`unsafe_get_var`) over `neotales.os.env` |
| [`neotales.os.keyring`](os/keyring/README.md) | `os/keyring` | Cross-platform keyring |
| [`neotales.os.user`](os/user/README.md) | `os/user` | User and group lookups |
| [`neotales.ospm`](ospm/facade/README.md) | `ospm/facade` | Unified manager facade and host detection |
| [`neotales.ospm.archives`](ospm/archives/README.md) | `ospm/archives` | Verified archives and release recipes |
| [`neotales.ospm.core`](ospm/core/README.md) | `ospm/core` | Validated package-manager types and shared errors |
| [`neotales.ospm.lang_tools`](ospm/lang_tools/README.md) | `ospm/lang_tools` | Language tool managers |
| [`neotales.ospm.linux`](ospm/linux/README.md) | `ospm/linux` | Linux system package managers |
| [`neotales.ospm.unix`](ospm/unix/README.md) | `ospm/unix` | Unix and BSD package managers |
| [`neotales.ospm.windows`](ospm/windows/README.md) | `ospm/windows` | Windows package managers and installers |
| [`neotales.resilience`](resilience/README.md) | `resilience` | Circuit breakers, bulkheads, and resilience policies |
| [`neotales.retry`](retry/README.md) | `retry` | Bounded retry policies with backoff |
| [`neotales.run_script`](run_script/README.md) | `run_script` | Runtime commands and temporary scripts |
| [`neotales.sprig`](sprig/README.md) | `sprig` | Sprig-compatible template helpers |
| [`neotales.ssh`](ssh/README.md) | `ssh` | SSH-2, channels, SFTP, and SCP |
| [`neotales.test_containers`](test_containers/README.md) | `test_containers` | Docker-backed integration test containers |
| [`neotales.test_containers_lite`](test_containers_lite/README.md) | `test_containers_lite` | Lightweight Docker CLI integration-test containers |
| [`neotales.tls.awslc`](tls/awslc/README.md) | `tls/awslc` | Opt-in AWS-LC TLS 1.3 client/server backend for `tls.Tls` over pinned `neotales/awslc@v5.19.0-1` archives (11 targets incl. musl and `windows-arm64`) |
| [`neotales.uuid`](uuid/README.md) | `uuid` | UUID generation and parsing |
| [`neotales.vaults`](vaults/README.md) | `vaults` | Unified secrets API over twelve backends (age/KeePass/local files, OS keyring, and AWS/Azure/GCP/Vault managers) |
| [`neotales.web`](web/README.md) | `web` | Blood-idiomatic web framework over `http.Exchange` with middleware, sessions/CSRF, static/SPA, health/metrics, and Inertia.js v1/v2 |
| [`neotales.win.accounts`](win/accounts/README.md) | `win/accounts` | Windows local users and groups |
| [`neotales.win.acl`](win/acl/README.md) | `win/acl` | Windows filesystem ACL management |
| [`neotales.win.cred`](win/cred/README.md) | `win/cred` | Windows Credential Manager |
| [`neotales.win.pe`](win/pe/README.md) | `win/pe` | Read and inspect Windows PE files |
| [`neotales.win.reg`](win/reg/README.md) | `win/reg` | Windows Registry |
| [`neotales.win.scheduler`](win/scheduler/README.md) | `win/scheduler` | Windows Task Scheduler |
| [`neotales.win.service`](win/service/README.md) | `win/service` | Windows Service Control Manager |
| [`neotales.x509`](x509/README.md) | `x509` | Certificates, CSRs, CRLs, and key containers |
| [`neotales.xmldsig`](xmldsig/README.md) | `xmldsig` | Hardened XML parser, Exclusive XML Canonicalization (exc-c14n), and XSW-guarded enveloped XMLDSig |

## Licence

[MIT](../LICENSE.md)
