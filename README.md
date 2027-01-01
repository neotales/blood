# neotales/blood

A Blood workspace containing 87 libraries for databases, operating systems, cloud services, and developer tools.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## What you can do

**Add a library.** From a Blood project, choose a package path from the list and add it from this repository:

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/args --name neotales.args
```

The `--name neotales.<...>` argument is required. Without it, Blood derives the package name from the subfolder basename, and subfolder basenames do not match the dotted `neotales.*` package names declared in `package.blood`. For example, `lib/db/api` declares `neotales.db`, `lib/docker/engine` declares `neotales.docker`, and `lib/os/env_unsafe` declares `neotales.os.env.unsafe`. Pass the exact `name:` from the package manifest with `--name`, and keep `--allow-ffi` on packages that require FFI.

`neotales.db.sqlite` also requires a grant for its `bsqlite` dependency in the consuming project's root `workspace.blood`:

```blood
Grant { via: ["neotales.db.sqlite", "bsqlite"], source: .Blood, caps: [.Clock, .Fs, .Random, .Stdio] }
```

See [CHANGELOG.md](CHANGELOG.md) for release notes.

**Run the workspace checks.** Install or update the Blood toolchain, then run the checks from the repository root. Blood is pre-alpha and has no backward compatibility before 1.0. 🧪

```sh
./eng/update-blood.vts
blood check
blood test
blood lint
```

## Packages

All 87 workspace packages are listed below. Each package name links to its README.

| Package | Path | Description |
| --- | --- | --- |
| [`neotales.age`](lib/age/README.md) | [`age`](lib/age/README.md) | age-encryption v1 file format with X25519, scrypt, and SSH recipients |
| [`neotales.amqp`](lib/amqp/README.md) | [`amqp`](lib/amqp/README.md) | AMQP 0-9-1 client, frame codec, and channel operations |
| [`neotales.args`](lib/args/README.md) | [`args`](lib/args/README.md) | CLI argument parsing and editing |
| [`neotales.asn1`](lib/asn1/README.md) | [`asn1`](lib/asn1/README.md) | Strict DER and PEM |
| [`neotales.audit`](lib/audit/README.md) | [`audit`](lib/audit/README.md) | Tamper-evident SHA-256 hash-chained audit pipeline, privacy redaction, and multi-dialect DB sink |
| [`neotales.audit.web`](lib/audit/web/README.md) | [`audit/web`](lib/audit/web/README.md) | HTTP audit bridge (`WebAuditHook`, `record_http_audit`, tenant-scoped `GET /audit` endpoint) |
| [`neotales.auth`](lib/auth/README.md) | [`auth`](lib/auth/README.md) | Tenant-scoped auth (Argon2id/PBKDF2, BLAKE3 tokens/API keys, TOTP/HOTP MFA, RBAC, offline JWT/JWKS, multi-dialect DB store) |
| [`neotales.auth.oidc`](lib/auth/oidc/README.md) | [`auth/oidc`](lib/auth/oidc/README.md) | OIDC/OAuth2 IdP (PKCE S256, PAR, refresh rotation, device grant, DCR) and RP/social client with JWK/JWKS rotation |
| [`neotales.auth.web`](lib/auth/web/README.md) | [`auth/web`](lib/auth/web/README.md) | HTTP auth guards, cookie CSRF, RBAC middleware, `VaelxAuditHook` bridge, and relocatable auth/admin routes |
| [`neotales.auth.webauthn`](lib/auth/webauthn/README.md) | [`auth/webauthn`](lib/auth/webauthn/README.md) | WebAuthn / Passkey registration (`none`, `packed`, `fido-u2f`, `apple`) and assertion verification with `signCount` anti-cloning |
| [`neotales.aws.auth`](lib/aws/auth/README.md) | [`aws/auth`](lib/aws/auth/README.md) | AWS SigV4 signing, HTTP client, and credential providers and chain |
| [`neotales.aws.s3`](lib/aws/s3/README.md) | [`aws/s3`](lib/aws/s3/README.md) | S3 buckets and objects, multipart upload, copy, batch delete, and presigned URLs |
| [`neotales.azure.auth`](lib/azure/auth/README.md) | [`azure/auth`](lib/azure/auth/README.md) | Azure Entra ID token acquisition (client secret/certificate, workload and managed identity, Azure CLI) with caching |
| [`neotales.cbor`](lib/cbor/README.md) | [`cbor`](lib/cbor/README.md) | Strict bounded RFC 8949 CBOR codec and RFC 9052/9053 `COSE_Key` decoder/encoder |
| [`neotales.clickhouse`](lib/clickhouse/README.md) | [`clickhouse`](lib/clickhouse/README.md) | Standalone ClickHouse HTTP client (JSONCompact/JSONEachRow codec, TCP and pluggable transport) |
| [`neotales.config`](lib/config/README.md) | [`config`](lib/config/README.md) | Layered configuration loader (JSON/JSONC, dotenv, INI, env, KeePass, Vaults) with interpolation and secret redaction |
| [`neotales.config.web`](lib/config/web/README.md) | [`config/web`](lib/config/web/README.md) | Web config bridge (`neotales.config.Config` -> `neotales.web.WebConfig`), `AppConfig` layer, and non-secret `/config/snapshot` route |
| [`neotales.crypto`](lib/crypto/README.md) | [`crypto`](lib/crypto/README.md) | AES, PBKDF2, scrypt, ECDSA, RSA, ML-DSA, ML-KEM, X-Wing, HPKE, Shamir, and HOTP/TOTP |
| [`neotales.crypto.aescbc`](lib/crypto/aescbc/README.md) | [`crypto/aescbc`](lib/crypto/aescbc/README.md) | Single-shot PBKDF2 plus AES-CBC and encrypt-then-MAC binary envelopes, wire compatible with dn-crypto and js-crypto |
| [`neotales.crypto.aesgcm`](lib/crypto/aesgcm/README.md) | [`crypto/aesgcm`](lib/crypto/aesgcm/README.md) | Single-shot PBKDF2 plus AES-GCM binary envelopes, wire compatible with dn-crypto and js-crypto |
| [`neotales.crypto.awslc`](lib/crypto/awslc/README.md) | [`crypto/awslc`](lib/crypto/awslc/README.md) | Opt-in AWS-LC + Argon2 backend for `crypto.Crypto` (all 19 operations) over pinned `neotales/awslc@v5.19.0-1` archives (11 targets incl. musl and `windows-arm64`) |
| [`neotales.d1`](lib/d1/README.md) | [`d1`](lib/d1/README.md) | Standalone Cloudflare D1 HTTP API v4 client and codec |
| [`neotales.darwin.keychain`](lib/darwin/keychain/README.md) | [`darwin/keychain`](lib/darwin/keychain/README.md) | macOS Keychain access |
| [`neotales.darwin.launchd`](lib/darwin/launchd/README.md) | [`darwin/launchd`](lib/darwin/launchd/README.md) | Build and inspect launchd service definitions on macOS |
| [`neotales.darwin.plist`](lib/darwin/plist/README.md) | [`darwin/plist`](lib/darwin/plist/README.md) | Parse and render Apple property list data |
| [`neotales.db`](lib/db/api/README.md) | [`db/api`](lib/db/api/README.md) | Unified database values, queries, transactions, pools, and service API |
| [`neotales.db.clickhouse`](lib/db/clickhouse/README.md) | [`db/clickhouse`](lib/db/clickhouse/README.md) | `neotales.db` adapter for ClickHouse over `neotales.clickhouse` |
| [`neotales.db.d1`](lib/db/d1/README.md) | [`db/d1`](lib/db/d1/README.md) | `neotales.db` adapter for Cloudflare D1 over `neotales.d1` |
| [`neotales.db.libsql`](lib/db/libsql/README.md) | [`db/libsql`](lib/db/libsql/README.md) | `neotales.db` adapter for libSQL/Turso over `neotales.libsql` (Hrana HTTP) |
| [`neotales.db.mssql`](lib/db/mssql/README.md) | [`db/mssql`](lib/db/mssql/README.md) | `neotales.db` adapter for SQL Server over `neotales.mssql` (TDS 7.4) |
| [`neotales.db.mysql`](lib/db/mysql/README.md) | [`db/mysql`](lib/db/mysql/README.md) | `neotales.db` adapter for MySQL over `neotales.mysql` |
| [`neotales.db.postgres`](lib/db/postgres/README.md) | [`db/postgres`](lib/db/postgres/README.md) | PostgreSQL v3 wire-protocol client |
| [`neotales.db.sqlite`](lib/db/sqlite/README.md) | [`db/sqlite`](lib/db/sqlite/README.md) | Pure-Blood SQLite 3 backend via `bsqlite`, supporting real `.db` files and `:memory:`, WAL, and transactions |
| [`neotales.docker`](lib/docker/engine/README.md) | [`docker/engine`](lib/docker/engine/README.md) | Docker Engine API models and mockable service |
| [`neotales.docker.bake`](lib/docker/bake/README.md) | [`docker/bake`](lib/docker/bake/README.md) | Docker Bake parsing and build plans |
| [`neotales.docker.buildkit`](lib/docker/buildkit/README.md) | [`docker/buildkit`](lib/docker/buildkit/README.md) | BuildKit solve contract and fixture |
| [`neotales.docker.compose`](lib/docker/compose/README.md) | [`docker/compose`](lib/docker/compose/README.md) | Compose v2 builders and parsers |
| [`neotales.docker.oci`](lib/docker/oci/README.md) | [`docker/oci`](lib/docker/oci/README.md) | OCI image references, digests, and registry policy |
| [`neotales.dotenv`](lib/dotenv/README.md) | [`dotenv`](lib/dotenv/README.md) | Parse, edit, diagnose, and render dotenv documents |
| [`neotales.exec`](lib/exec/README.md) | [`exec`](lib/exec/README.md) | Run commands and find executables |
| [`neotales.exec_script`](lib/exec_script/README.md) | [`exec_script`](lib/exec_script/README.md) | Constrained shell-like script language |
| [`neotales.gcp.auth`](lib/gcp/auth/README.md) | [`gcp/auth`](lib/gcp/auth/README.md) | Google Cloud auth (service-account and authorized-user, ADC, metadata server, `gcloud` CLI) with token caching |
| [`neotales.gotmpl`](lib/gotmpl/README.md) | [`gotmpl`](lib/gotmpl/README.md) | Go template lexer, parser, and renderer |
| [`neotales.keepass`](lib/keepass/README.md) | [`keepass`](lib/keepass/README.md) | KeePass KDBX 3/4 database read/write, XML, entry CRUD, and TOTP/HOTP |
| [`neotales.ldap`](lib/ldap/README.md) | [`ldap`](lib/ldap/README.md) | Pure-Blood LDAPv3 BER wire client (Bind, Search, StartTLS, LDAPS) with RFC 4514/4515 escaping |
| [`neotales.libsql`](lib/libsql/README.md) | [`libsql`](lib/libsql/README.md) | Standalone libSQL/Turso Hrana v2/v3 HTTP client and codec |
| [`neotales.linux.keyring`](lib/linux/keyring/README.md) | [`linux/keyring`](lib/linux/keyring/README.md) | Linux kernel key-retention service access |
| [`neotales.linux.libsecret`](lib/linux/libsecret/README.md) | [`linux/libsecret`](lib/linux/libsecret/README.md) | Linux Secret Service access |
| [`neotales.linux.mounts`](lib/linux/mounts/README.md) | [`linux/mounts`](lib/linux/mounts/README.md) | Read and manage Linux mount information |
| [`neotales.linux.systemd`](lib/linux/systemd/README.md) | [`linux/systemd`](lib/linux/systemd/README.md) | Encode systemd unit files and build sd_notify payloads |
| [`neotales.linux.users`](lib/linux/users/README.md) | [`linux/users`](lib/linux/users/README.md) | Linux user and group operations |
| [`neotales.mssql`](lib/mssql/README.md) | [`mssql`](lib/mssql/README.md) | Standalone SQL Server TDS 7.4 client, codec, and connection pool |
| [`neotales.mysql`](lib/mysql/README.md) | [`mysql`](lib/mysql/README.md) | Standalone MySQL 8+ wire-protocol client and connection pool |
| [`neotales.nats`](lib/nats/README.md) | [`nats`](lib/nats/README.md) | NATS protocol client and message handling |
| [`neotales.notifications`](lib/notifications/README.md) | [`notifications`](lib/notifications/README.md) | Multi-sink alerting router (Webhook/HMAC, Slack, Discord, Teams, Gotify, ntfy, SMS, Email seam) with SSRF policy and dedupe |
| [`neotales.os`](lib/os/elevated/README.md) | [`os/elevated`](lib/os/elevated/README.md) | Process elevation |
| [`neotales.os.env`](lib/os/env/README.md) | [`os/env`](lib/os/env/README.md) | Environment and PATH management |
| [`neotales.os.env.unsafe`](lib/os/env_unsafe/README.md) | [`os/env_unsafe`](lib/os/env_unsafe/README.md) | Opt-in OS process-environment FFI (`unsafe_set_var`/`unsafe_unset_var`/`unsafe_get_var`) over `neotales.os.env` |
| [`neotales.os.keyring`](lib/os/keyring/README.md) | [`os/keyring`](lib/os/keyring/README.md) | Cross-platform keyring |
| [`neotales.os.user`](lib/os/user/README.md) | [`os/user`](lib/os/user/README.md) | User and group lookups |
| [`neotales.ospm`](lib/ospm/facade/README.md) | [`ospm/facade`](lib/ospm/facade/README.md) | Unified manager facade and host detection |
| [`neotales.ospm.archives`](lib/ospm/archives/README.md) | [`ospm/archives`](lib/ospm/archives/README.md) | Verified archives and release recipes |
| [`neotales.ospm.core`](lib/ospm/core/README.md) | [`ospm/core`](lib/ospm/core/README.md) | Validated package-manager types and shared errors |
| [`neotales.ospm.lang_tools`](lib/ospm/lang_tools/README.md) | [`ospm/lang_tools`](lib/ospm/lang_tools/README.md) | Language tool managers |
| [`neotales.ospm.linux`](lib/ospm/linux/README.md) | [`ospm/linux`](lib/ospm/linux/README.md) | Linux system package managers |
| [`neotales.ospm.unix`](lib/ospm/unix/README.md) | [`ospm/unix`](lib/ospm/unix/README.md) | Unix and BSD package managers |
| [`neotales.ospm.windows`](lib/ospm/windows/README.md) | [`ospm/windows`](lib/ospm/windows/README.md) | Windows package managers and installers |
| [`neotales.resilience`](lib/resilience/README.md) | [`resilience`](lib/resilience/README.md) | Circuit breakers, bulkheads, and resilience policies |
| [`neotales.retry`](lib/retry/README.md) | [`retry`](lib/retry/README.md) | Bounded retry policies with backoff |
| [`neotales.run_script`](lib/run_script/README.md) | [`run_script`](lib/run_script/README.md) | Runtime commands and temporary scripts |
| [`neotales.sprig`](lib/sprig/README.md) | [`sprig`](lib/sprig/README.md) | Sprig-compatible template helpers |
| [`neotales.ssh`](lib/ssh/README.md) | [`ssh`](lib/ssh/README.md) | SSH-2, channels, SFTP, and SCP |
| [`neotales.test_containers`](lib/test_containers/README.md) | [`test_containers`](lib/test_containers/README.md) | Docker-backed integration test containers |
| [`neotales.test_containers_lite`](lib/test_containers_lite/README.md) | [`test_containers_lite`](lib/test_containers_lite/README.md) | Lightweight Docker CLI integration-test containers |
| [`neotales.tls.awslc`](lib/tls/awslc/README.md) | [`tls/awslc`](lib/tls/awslc/README.md) | Opt-in AWS-LC TLS 1.3 client/server backend for `tls.Tls` over pinned `neotales/awslc@v5.19.0-1` archives (11 targets incl. musl and `windows-arm64`) |
| [`neotales.uuid`](lib/uuid/README.md) | [`uuid`](lib/uuid/README.md) | UUID generation and parsing |
| [`neotales.vaults`](lib/vaults/README.md) | [`vaults`](lib/vaults/README.md) | Unified secrets API over twelve backends (age/KeePass/local files, OS keyring, and AWS/Azure/GCP/Vault managers) |
| [`neotales.web`](lib/web/README.md) | [`web`](lib/web/README.md) | Blood-idiomatic web framework over `http.Exchange` with middleware, sessions/CSRF, static/SPA, health/metrics, and Inertia.js v1/v2 |
| [`neotales.win.accounts`](lib/win/accounts/README.md) | [`win/accounts`](lib/win/accounts/README.md) | Windows local users and groups |
| [`neotales.win.acl`](lib/win/acl/README.md) | [`win/acl`](lib/win/acl/README.md) | Windows filesystem ACL management |
| [`neotales.win.cred`](lib/win/cred/README.md) | [`win/cred`](lib/win/cred/README.md) | Windows Credential Manager |
| [`neotales.win.pe`](lib/win/pe/README.md) | [`win/pe`](lib/win/pe/README.md) | Read and inspect Windows PE files |
| [`neotales.win.reg`](lib/win/reg/README.md) | [`win/reg`](lib/win/reg/README.md) | Windows Registry |
| [`neotales.win.scheduler`](lib/win/scheduler/README.md) | [`win/scheduler`](lib/win/scheduler/README.md) | Windows Task Scheduler |
| [`neotales.win.service`](lib/win/service/README.md) | [`win/service`](lib/win/service/README.md) | Windows Service Control Manager |
| [`neotales.x509`](lib/x509/README.md) | [`x509`](lib/x509/README.md) | Certificates, CSRs, CRLs, and key containers |
| [`neotales.xmldsig`](lib/xmldsig/README.md) | [`xmldsig`](lib/xmldsig/README.md) | Hardened XML parser, Exclusive XML Canonicalization (exc-c14n), and XSW-guarded enveloped XMLDSig |

## Repository layout

- [`workspace.blood`](workspace.blood) defines the workspace with `members: ["lib/**"]`.
- [`lib/README.md`](lib/README.md) lists package dependencies and install details.
- [`CHANGELOG.md`](CHANGELOG.md) records changes for each release.
- [`eng/`](eng/update-blood.vts) contains Blood toolchain automation.
- [`.github/workflows/ci.yml`](.github/workflows/ci.yml) runs the workspace checks.

## Licence

[MIT](LICENSE.md)
