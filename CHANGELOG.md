# Changelog

Changes to the `neotales/blood` workspace are recorded here, newest first. Blood is pre-alpha and has no backward compatibility before 1.0, so breaking changes can appear in any release.

## [Unreleased]

### Toolchain & Dependencies

- Upgraded the workspace, `package.lock` (all 15 `anomalyco/blood` dependencies), `.github/workflows/ci.yml` (`BLOOD_VERSION: "0.0.30"` + SHA256 pin), `eng/cross-build-xplat-tests.sh`, and package docs from Blood `v0.0.29` to Blood `v0.0.30` (zero public `std/`/`pkg/` API changes; added root `blood-lint.json` marking `neotales.tls.awslc.OwnedCtx` as affine).

## v0.0.7

### Toolchain & Dependencies

- Upgraded the workspace, `package.lock` (all 15 `anomalyco/blood` dependencies), `.github/workflows/ci.yml` (`BLOOD_VERSION: "0.0.29"` + SHA256 pin), `eng/cross-build-xplat-tests.sh`, and package docs from Blood `v0.0.28` to Blood `v0.0.29`.
  - Updated all 14 client TLS drivers for `tls.Tls.open_client`'s new `groups: [tls.Group]` parameter (`[]` = backend default).
  - Updated `neotales.auth` `verify_pkg_jwt` for `jwt.Validation.audience: .Any` (preserving caller-checked `aud` semantics) and `neotales.web` `WebMetrics` for `metrics.Registry.register`.
  - Removed `pub` from `std.crypto.Wipe` `impl` methods in `neotales.crypto` and `neotales.x509` per Blood `0.0.29` `impl` visibility rules.
  - Kept `neotales.crypto` pure-Blood P-256/P-384/P-521/RSA and `neotales.aws.auth` intact (upstream `crypto.Unaudited` returns `Error.Unsupported` for all 9 asymmetric ops; `neotales.crypto` provides pure-Blood ECDH, P-521, keygen, RFC 6979, prehash, compressed SEC 1, DER↔raw transcoding, RSA CRT, and `BigUint`).

### New packages

- **`neotales.tls.awslc`** (`lib/tls/awslc/`) and **`neotales.crypto.awslc`** (`lib/crypto/awslc/`): opt-in AWS-LC backends adapted from upstream Blood `v0.0.29` (`tls.awslc` / `crypto.awslc`), backed by pinned `neotales/awslc@v5.19.0-1` archives across all 11 targets (including `x86_64-unknown-linux-musl`, `aarch64-unknown-linux-musl`, and `windows-arm64`). Workspace expanded from 85 to 87 library packages; bumped all 87 library packages and `tools/xplat_tests` to `version: "0.0.7"`. See `docs/cross-compilation.md` Section 5.

### Breaking changes

- **`neotales.amqp`, `neotales.ldap`, `neotales.mssql`, `neotales.mysql`, `neotales.nats`, `neotales.db.postgres`, `neotales.db.mysql`, `neotales.db.mssql`**: Blood `0.0.29` requires `needs { std.os.Libc }` on `std.os.from_raw`. These 8 packages now declare `ffi: Ffi {}` (`allow_ffi: true` on `db.mysql` → `mysql` and `db.mssql` → `mssql`) and require `std.os.Libc` at application roots (`provide { std.sys.Host, std.os.Libc }`). Test-only listeners in `aws/*`, `azure/auth`, `clickhouse`, `d1`, `gcp/auth`, `libsql`, `test_containers*`, and `vaults` were refactored to `accept_nonblocking_borrowed` so they remain FFI-free.

- **`neotales.exec_script`**: aligned script syntax and runtime to the VaelShell (`vsh`) subset, removing legacy `.vrun` forms:
  - **Variables & env**: replaced bare `NAME=val` and `KEY=VAL cmd` with `let` (immutable), `var`/`:=` (mutable), `const`, `NAME = val`/`$NAME = val`, `export NAME = val`/`export NAME := val`, `unset NAME`, and quoted `"KEY=VAL" cmd` per-command overrides.
  - **Runtime vars**: replaced `$?`/`$EXIT_CODE`, `$0`–`$9`/`$#`/`$@`/`$*`/`shift`, and `$VAEL_*` with `$LAST_EXIT_CODE` (`$env.LAST_EXIT_CODE`), `$PWD`/`$CWD`, `$host.{OS,ARCH,OS_FAMILY,EXE_SUFFIX,PATH_SEP}`, `$args` (`$args[i]`), and `$env.KEY`.
  - **Control flow & arithmetic**: enforced strict `if ... { } else if ... { } else { }` (rejecting `elif`/`elseif`), replaced `$((...))` with `$(expr)` arithmetic (and RHS unquoted arithmetic), replaced `try { } catch N { }` and `set -e` with single-arm `try { } catch (err) { }` (`$err.code`, `$err.message`), and updated `for [i,] x in ...` to iterate ranges (`1..10`, `1..=10`), list literals (`["a", "b"]`), `$args`, and `$(...)` lines (including `$(read-file ...)` and `$(glob ...)`).
  - **Builtins & predicates**: removed POSIX `test`, `[`, `set`, `shift`, and `:`; added VaelShell predicates (`path-exists`/`exists`, `is-file`, `is-dir`, `is-symlink`, `is-executable`, `is-readable`, `is-writable`, `is-empty`, `is-not-empty`) in both command and call (`is-file($p)`) forms alongside `-e`/`-f`/`-d`/`-L`/`-x`/`-r`/`-w`/`-s`/`-z`/`-n` condition aliases, plus core `print`, `println`, `eprint`, `eprintln`, `read-file`, and `glob`.

### Highlights

- **`neotales.exec_script`**:
  - Added `//` line comments, `/* ... */` block comments, line-1 `#!` shebang, UTF-8 BOM skip, backtick interpolated strings (`` `...` ``), full VaelShell escapes (`\a \b \f \v \e \0 \` \xHH \uHHHH \u{...}`), and `<<-EOF` tab-stripping heredocs.
  - Brought portable POSIX fallbacks to full 26-utility parity with `vaelshell.posix` by adding `ls`, `stat`, `head`, `tail`, `wc`, `grep` (bounded linear-time Thompson NFA), `basename`, `dirname`, `tee`, `env`, `sort`, `join` (`SecureMap`-indexed), `tr`, `rmdir`, `ln`, and `nohup` alongside the existing 10 (`echo`, `printf`, `cat`, `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`), all honoring `MAX_SCRIPT_READ_BYTES`, `max_output_bytes`, symlink-traversal refusal, and recursion/walk depth caps.

## v0.0.6

### Toolchain & Dependencies

- Upgraded the workspace, `package.lock` (all 15 `anomalyco/blood` packages including transitive `crypto` via `jwt`), `.github/workflows/ci.yml`, `eng/cross-build-xplat-tests.sh`, and package docs from Blood `v0.0.26` to Blood `v0.0.28` (covering both `v0.0.27` and `v0.0.28` migrations).
- Added `source: .Blood` to root `workspace.blood` `Grant` entries (required by Blood `0.0.27+`).
- Added SHA-pinned GitHub CodeQL workflow (`.github/workflows/codeql.yml`) scanning `actions` and the Unix/stub C FFI shims (`c-cpp`).

### New packages

- `neotales.cbor` (`lib/cbor`): strict deterministic CBOR (RFC 8949) encoder/decoder with bounded nesting, duplicate-key rejection, and trailing-byte checks, plus COSE_Key (RFC 9052/9053) decoding.
- `neotales.auth.webauthn` (`lib/auth/webauthn`): WebAuthn / Passkeys `authenticatorData` parser, `clientDataJSON` validation, attestation (`none`, `packed`, `fido-u2f`, `apple`), assertion signature verification, and `signCount` anti-cloning checks.
- `neotales.xmldsig` (`lib/xmldsig`): Exclusive XML Canonicalization (`exc-c14n`), XMLDSig enveloped sign/verify (`ECDSA-SHA256/384`, `Ed25519`, `RSA-SHA256`), and XSW structural guards (unique IDs, DTD/XXE rejection, verified-subtree return).
- `neotales.ldap` (`lib/ldap`): LDAPv3 BER wire client (RFC 4511) with `BindRequest`/`SearchRequest`, StartTLS (`LdapTlsClient`), RFC 4515 filter escaping, and RFC 4514 DN escaping.
- Workspace expanded from 81 to 85 library packages; bumped all 85 library packages and `tools/xplat_tests` to `version: "0.0.6"`.

### Breaking changes

- **`neotales.win.acl`**: replaced `pub extern service Native` with `pub shareable extern service Sys` (raw FFI methods are now `priv` so callers cannot bypass SDDL/NUL validation).
- **`neotales.ospm`, `neotales.ospm.linux`, `neotales.ospm.unix`**: live command execution wrappers now require `needs { std.sys.Env }` (in addition to `std.sys.Process`) to preserve inherited host environment via `Command.inherit_env()`. `Manager.{install,remove}_command` for Winget/Chocolatey/Scoop now enforce metacharacter and drive-prefix validation via `checked_*`.
- **`neotales.db`**: `IsolationLevel.begin_sql(.Mysql)` now emits `"SET TRANSACTION ISOLATION LEVEL <name>; START TRANSACTION"` instead of invalid MySQL `"START TRANSACTION ISOLATION LEVEL <name>"`.
- **`neotales.auth` & `neotales.auth.web`**:
  - `AuthEngine` gained `mfa_prev_keys: Vec<(str, Vec<u8>)>` (external struct-literal construction must switch to `AuthEngine.new` + `with_prev_mfa_key(s)`); `verify_mfa`/`confirm_mfa` now accept retired `key_id`s present in the ring.
  - `session_mfa_verified` now requires `sess.mfa_verified_at.is_some()` (magic-link sessions minted after MFA enrollment no longer count as MFA-verified).
- **`neotales.ssh`**: username validation now rejects empty strings, NUL/control bytes (`< 0x20`, `0x7F`), `$`, `\`, and lengths `> 64 KiB` (including `ssh_config` `User` directives).
- **`neotales.x509`**: `Pkcs12Bundle.from_der` now strictly requires `cert.public_key().same_key(private_key.public_key())` for the leaf certificate and no longer falls back to mismatched `localKeyID` pairing.
- **`neotales.crypto.aesgcm`**: `seal_secret` and `open_secret` now fail with `GcmError.LimitExceeded` when `aad.len() > 0xFFFFFFFF` or the sealed envelope exceeds `MAX_SEALED_SECRET_BYTES` (`64 MiB`).
- **`neotales.ldap`**: `LdapClient.config()` and `LdapTlsClient.config()` now redact `bind_password` to `""`.
- **`neotales.docker`**: `decode_body` now strictly rejects combined or repeated `Transfer-Encoding` headers (only a single `"chunked"` header is accepted).
- **`neotales.mysql`, `neotales.mssql`, `neotales.d1`, `neotales.libsql`**: `close_all()` on `MysqlPool`, `MssqlPool`, `D1Pool`, and `LibsqlPool` now permanently marks the pool closed so subsequent `acquire()` fails closed and `release()` drops connections; `LibsqlPool` also enforces per-checkout provenance IDs.
- **`neotales.libsql` & `neotales.db.libsql`**: `LibsqlClient.new` and `LibsqlPool.new` now accept TLS configurations over `tls.Tls` instead of failing closed.
- **`neotales.linux.libsecret`, `neotales.darwin.keychain`, `neotales.win.cred`**: `SecretStore.store`, `set`, `KeychainItem.generic`, and `Credential.generic` changed `secret: Vec<u8>` to `secret: [u8]` (auto-borrows for `Vec<u8>` callers; custom `SecretStore` layers must update signatures).
- **`neotales.win.{accounts,reg,scheduler,service}`**: store service traits gained `is_available()` (custom layers must implement it).
- **`neotales.linux.mounts` & `neotales.linux.systemd`**: `Mounts.is_mounted` now fails with `MountError.Parse` on NUL paths instead of returning `false`; fresh `systemd` unit installs now use mode `0644`.
- **`neotales.retry`**: `parse_retry_after_ms` now parses RFC 9110 HTTP-date headers and returns `Some(ms)` (previously `None`).
- **`neotales.exec_script`**: external commands exceeding `max_output_bytes` now fail with a capture-limit `ExecError`, capture buffers are capped at append time, and `< FILE` / `for-lines` / `cat` reject files `> 16 MiB` or non-regular files via `read_regular_bounded`.

### Capability expansions

- **`neotales.db.sqlite` & dependents (`audit`, `audit/web`, `auth`, `auth/web`, `d1`, `db/d1`, `vaults`, `tools/xplat_tests`)**: `bsqlite` gained `.Random` in Blood `0.0.27`; consumers of `neotales.db.sqlite` must update their root `workspace.blood` grant to `Grant { via: ["neotales.db.sqlite", "bsqlite"], source: .Blood, caps: [.Clock, .Fs, .Random, .Stdio] }`.
- **`neotales.auth`, `neotales.auth.oidc`, `neotales.auth.web`**: JWT signing/verification, OIDC provider/RP/logout helpers, and auth web guard/middleware/routes now require `needs { crypto.Crypto }` (direct `Dep { name: "crypto", source: .Blood }` added); applications and tests must provide a `crypto.Crypto` layer (e.g., `crypto.Unaudited` or `crypto.awslc`).
- **`neotales.aws.auth`, `neotales.aws.s3`, `neotales.azure.auth`, `neotales.gcp.auth`**: added `Dep { name: "tls", source: .Blood, caps: [.Fs] }` for `tls.Tls` HTTPS transports and `std.sys.Clock` on plaintext HTTP transports (replacing `WouldBlock` busy-spins with 1 ms backoff).
- **`neotales.vaults`**: `hashicorp`, `infisical`, and `vaultwarden` backends gained `needs { std.sys.Clock }`.
- **`neotales.db.postgres`**: added `Dep { name: "tls", source: .Blood, caps: [.Fs] }` (`PgTlsClient`) and `needs { std.sys.Clock }` on `PgConnection`/`PgPool`/`PgDb`/`PgTxDb`.
- **`neotales.libsql` & `neotales.db.libsql`**: `LibsqlClient`, `LibsqlTransaction`, `LibsqlPool.acquire`, and `LibsqlDb` now require `needs { tls.Tls, std.sys.Net, std.sys.Clock, std.sys.Random, std.sys.TlsRoots }`.

### Highlights

- **Crypto, Auth & PKI (`neotales.crypto`, `aesgcm`, `aescbc`, `x509`, `auth`, `auth.oidc`, `age`, `keepass`, `vaults`)**:
  - Added `SecretGenerator` chainable builder, `CHARSET_*` constants, and `PasswordPolicy` fluent builders in `neotales.crypto` (`pwgen.blood`), plus general-purpose `PasswordHasher` (`password_hash.blood`) supporting Argon2id (OWASP default), scrypt, PBKDF2-SHA256/384/512, and `$2b$`/`$2a$`/`$2y$` bcrypt with `VerifyLimits` DoS caps, `verify_status`/`needs_rehash`, constant-time comparisons, and volatile zeroization.
  - Added HChaCha20 + XChaCha20-Poly1305, AES-256-CTR+HMAC-SHA256 EtM (streaming HMAC), unbiased rejection-sampled `pwgen`, `ShamirShare.{to_text,from_text}`, ECDSA DER/raw transcoding, webhook HMAC-SHA256 hex helpers, and RSA-PSS-SHA384/SHA512 (`sign_pss_sha384/512`, `verify_pss_sha384/512`).
  - Promoted versioned `seal_secret`/`open_secret` into `neotales.crypto.aesgcm` and added `AuthEngine.mfa_prev_keys` retired-key ring for zero-downtime TOTP key rotation.
  - Added `JwtVerifier` RS256/RS384/PS256 verification, RFC 7638 JWK thumbprints, DPoP (RFC 9449) proof signer/verifier, and OIDC Back-Channel Logout token builder/verifier.
  - Added `Validity.from_unix`, `UtcTime.from_unix`, `Certificate.{to_der_base64,from_der_base64,fingerprint_sha256}`, `is_encrypted_pem`, raw `PublicKey` accessors, `Pkcs12Bundle.from_der`, and `SshKrlBuilder`.
  - Broad secret-zeroization and hot-path allocation cleanup across `age`, `auth`, `crypto`, `aescbc`, `aesgcm`, `keepass`, `vaults`, and `x509` (stack-buffered armor encoding, streaming KeePass block MACs, borrowed X.509 pool scans).
- **SSH & OpenSSH 10.6/10.7 Hardening (`neotales.ssh`)**:
  - Added stateful SSH-agent server opcodes `6/17/18/19` with strict zeroization and canonical mpints.
  - Applied OpenSSH 10.6/10.7 hardening: strict username validation, control/escape sanitization, algorithm/channel bounds, and zeroization fixes.
- **TLS 1.3 Wiring & Protocol/Pool Hardening (`aws/*`, `azure/auth`, `gcp/auth`, `db/postgres`, `libsql`, `db/libsql`, `db/sqlite`, `amqp`, `docker`, `clickhouse`, `d1`, `web`, `ldap`, `nats`, `mysql`, `mssql`)**:
  - Wired `tls.Tls` HTTPS/TLS 1.3 across cloud auth/S3 clients, `PgTlsClient` (`SSLRequest` -> TLS 1.3), and `LibsqlClient`, plus `SqliteTxDb` and `ClickhouseTransport`/`D1Transport` `HttpsForConfig`/`HttpsSystemForConfig`/`system_roots()`.
  - Eliminated 100% CPU `WouldBlock` busy-spins across cloud and DB transports; added atomic AMQP channel demux (`MAX_PENDING_FRAMES = 4096`), Docker `@sha256:` digest pulls, LDAP `MAX_SEARCH_ENTRIES` + `close()` zeroization, and Web `keys_view()` eviction.
- **Templates, Config, Exec, Retry & Platform Polish (`gotmpl`, `sprig`, `config`, `config/web`, `exec_script`, `ospm/*`, `retry`, `db/api`, `db/clickhouse`, `os/*`, `linux/*`, `darwin/*`, `win/*`)**:
  - Indexed merges and single-pass lookups in `config`, `docker/compose`, `db/api`, `db/clickhouse`, `ospm/lang_tools`, and `os/env` snapshots.
  - Added `gotmpl`/Sprig template helpers, RFC 9110 HTTP-date `Retry-After` parsing, bounded `exec_script` captures and `read_regular_bounded` reads, `ospm/core` URL credential headroom redaction, `launchd`/`systemd` `read_regular_bounded_nofollow` + rollback, `win/reg` `blood_win_reg_key_exists` C shim, `win/scheduler` `LogonType`/`user_id`, `win/pe` `rva_offset_and_end`, and `impl std.Show` across platform error types.

## v0.0.5

### Toolchain & Dependencies

- Upgraded the workspace, `package.lock` (all 13 `anomalyco/blood` packages plus new pure-Blood `brotli`), `.github/workflows/ci.yml`, `eng/cross-build-xplat-tests.sh`, and package docs to Blood `v0.0.26`.

### New Features (`brotli` & `tls.Tls`)

- **`neotales.web`**: added pure-Blood `brotli` (`caps: []`) with full `q`-value `Accept-Encoding` negotiation (`br` preferred over `gzip` on ties, `q=0` exclusion, gzip fallback), `CompressionConfig.{enable_brotli, brotli_level}`, and `maybe_compress_negotiated`, while keeping legacy unlabeled `maybe_compress` gzip-only.
- **`neotales.d1`, `neotales.clickhouse`, `neotales.vaults`**: added sans-I/O `tls.Tls` HTTPS / TLS 1.3 transports (`D1Transport.{Https, HttpsSystem}`, `ClickhouseTransport.{Https, HttpsSystem, TcpForConfig}`, `VaultHttp` / `VaultHttpTls` / `VaultHttpSystem`) with RFC 8446 §6.1 unauthenticated EOF rejection and fatal alert flushing.
- **`neotales.nats` & `neotales.amqp`**: added `NatsTlsClient` (STARTTLS upgrade + `close(move c)`) and `AmqpTlsConnection` / `AmqpTlsChannel` (`amqps://` direct TLS 1.3) with volatile secret frame zeroing and clean `close_notify`.
- **`neotales.mysql` & `neotales.mssql`**: added linear `MysqlTlsConnection` (`SSLRequest` upgrade + pre-TLS smuggling check) and `MssqlTlsConnection` (TDS 8.0 `EncryptMode.Strict` TLS before `PRELOGIN`) with fragmented-record handling and framed secret zeroing.

### Capability & Manifest Updates

- Added `Dep { name: "tls", source: .Blood, caps: [.Fs] }` to `neotales.d1`, `neotales.clickhouse`, `neotales.vaults`, `neotales.nats`, `neotales.amqp`, `neotales.mysql`, and `neotales.mssql` (propagating `.Fs` to `neotales.db.d1`, `neotales.db.clickhouse`, `neotales.db.mysql`, and `neotales.db.mssql`).
- Added explicit `Dep { name: "neotales.db" }` to `neotales.audit.web`, `neotales.auth.web`, and `neotales.d1` (`test_deps`) for Blood `v0.0.26` (`#8925`).
- Removed obsolete `Grant { via: ["http", "tls"] }` from `workspace.blood`.
- Bumped all 81 library packages and `tools/xplat_tests` to `version: "0.0.5"`.

## v0.0.4

### Breaking changes

- `neotales.web`: renamed `ApiResponse.to_json_str`, `ApiCollection.to_json_str`, and `ApiOperation.to_json_str` to `.to_json()` (and added `ApiError.to_json`). `resolve_client_ip` now fails closed to `"unknown"` when `peer` is `Option.None`. `ApiError.to_problem_json` now always emits `"type":"about:blank"` (never `null`) and redacts all `5xx` error details.
- `neotales.sprig`: fixed `required` to the standard 2-argument form `required "msg" $val`.
- `neotales.win.acl`: `Ace.to_sddl` and `Dacl.to_sddl` now declare `fails { AclError }` to reject SDDL injection inputs.
- `neotales.darwin.launchd`: added `KeepAliveValue.BoolMap(Vec<(str, bool)>)` and bounded `umask` to `0..=0o777`.
- `neotales.vaults`: `HashiCorpVault.new_v1`, `HashiCorpVault.new_v2`, and `InfisicalVault.with_secret_path` now declare `fails { VaultError }`; normalized backend `close()` signatures to `move v`.
- `neotales.resilience`: added `BreakerError.WindowTooLarge`.

### Capability expansions

- `neotales.amqp`: `basic_ack`, `basic_nack`, and `basic_reject` added `std.sys.Clock`.
- `neotales.mysql`, `neotales.db.mysql`, `neotales.mssql`, `neotales.db.mssql`, `neotales.d1`, `neotales.db.d1`, `neotales.clickhouse`, and `neotales.db.clickhouse`: TCP I/O paths added `std.sys.Clock` for deadline-bounded backoff (`neotales.db.mysql` now declares `.Clock` on its `neotales.mysql` dependency).
- `neotales.web`: added dependency on Blood stdlib `html`.

### New packages

- `neotales.crypto.aesgcm` (`lib/crypto/aesgcm`): AES-GCM payload codec package.
- `neotales.crypto.aescbc` (`lib/crypto/aescbc`): AES-CBC payload codec package.
- Workspace expanded from 79 to 81 library packages, all bumped to `version: "0.0.4"`.

### Toolchain & CI

- Upgraded workspace to Blood `v0.0.25`.
- Switched CI to Linux-only cross-compilation with compiler-free cross-platform (`xplat`) end-to-end test execution, fetching packages prior to cross-build and pinning `xwin` SDK `10.0.22621`.
- Fixed Zig version checking and skipped Zig setup on `windows-amd64`.

### Highlights

- **Crypto (`neotales.crypto`, `aesgcm`, `aescbc`)**: added ML-KEM-512/768/1024, X-Wing hybrid KEM (RFC 9180 HPKE KEM ID `0x647a`), RFC 9180 HPKE base mode, AES-KW/KWP, ECDH, scrypt (with SIMD acceleration and configurable memory cap), Shamir GF(256), and TOTP/HOTP; added butterfly ML-DSA NTT, deduplicated PBKDF2-SHA384, and expanded in-place secret zeroization.
- **Age & KeePass (`neotales.age`, `neotales.keepass`)**: added ML-KEM-768+X25519 hybrid encryption, streaming, and encrypted OpenSSH key support in `age`; brought `keepass` to KDBX 4.1 parity with tombstone UUID merging, OTP algorithm mapping, and secret-hygiene/perf improvements.
- **SSH & X.509 (`neotales.ssh`, `neotales.x509`)**: added hybrid ML-KEM KEX, EtM MACs, directional MAC setters, rekey timing, and bounded send retries in `ssh`; added X.509 path validation, exact trust anchors, EKU/CRL hardening, OpenSSH GCM support, and secret wiping.
- **Docker & Test Containers (`neotales.docker.*`, `neotales.test_containers*`)**: security hardening, perf, and Engine/Compose/OCI parity; bounded log fetches, readiness liveness, HTTP status overflow guards, wait-race fixes, parity builders, and TOCTOU avoidance in `test_containers_lite`.
- **Exec, Args & UUID (`neotales.exec`, `neotales.args`, `neotales.uuid`)**: neutralized `cmd`/PowerShell quoting breakouts, fixed pipefail cancellation and Windows executable discovery, added security caps/redaction, and implemented SIMD `u8x16` hex parsing and formatting for `uuid`.
- **Web (`neotales.web`, `neotales.audit.web`)**: security, performance, and ergonomic fixes across compression, config, session rotation, rate limiting, and fail-closed peer-less XFF handling.
- **ASN.1, AMQP, Dotenv & Config (`neotales.asn1`, `neotales.amqp`, `neotales.dotenv`, `neotales.config`)**: security/perf/ergonomics hardening; fixed AMQP blocked pump fallthrough, channel ID reclamation, and secret wipes.
- **Retry, Resilience, Sprig & Gotmpl (`neotales.retry`, `neotales.resilience`, `neotales.sprig`, `neotales.gotmpl`)**: flattened `else-with` arms, indexed call graph, bounded `required`, and correctness/security/parity fixes.
- **Platform packages (`neotales.darwin.*`, `neotales.linux.*`, `neotales.win.*`)**: secret temp wiping, condvar deadline/return-code fixes, plist writer budgets, launchd parity, systemd rollback, mode-preserving store writes, `O(N^2)` fix in `merged_lines`, and Windows security/perf/parity fixes.
- **Database drivers (`neotales.mysql`, `neotales.mssql`, `neotales.d1`, `neotales.clickhouse`, `neotales.db.*`)**: partial-write loops, secret zeroization, `COM_QUIT` ordering, strict loopback and fail-closed URL parsing, PLP/prelogin bounds, provenance-stamped pool checkouts rejecting foreign clients, framing/SQL-lexer hardening, and dollar-rewrite/statistics fixes.
- **NATS, Notifications & Vaults (`neotales.nats`, `neotales.notifications`, `neotales.vaults`)**: fail-closed socket mode, redacted `Show`, single header encodes, JetStream acks, injection and router perf fixes; wipe-after-clone fixes, age key wipes, case-insensitive endpoint redaction, and URI/path validation in `vaults`.

### Documentation

- Added comprehensive READMEs and documentation across all 81 library packages (crypto, age, keepass, x509, asn1, ssh, web, auth, audit, config, vaults, docker, test_containers, amqp, nats, resilience, retry, notifications, db/drivers, os/exec/scripts/args/dotenv/templates/uuid, ospm, cloud auth/s3, and linux/darwin/win platform packages).
- Documented musl/Alpine cross-compilation linking guidance and why `neotales.web` REST envelopes skip `std.Json`.

## v0.0.3

### Breaking changes

- Isolated the `neotales.os.env` C FFI (`blood_env_os_*`, `unsafe_get_var`, `unsafe_set_var`, `unsafe_unset_var`, `Sys`) into the opt-in `neotales.os.env.unsafe` package (`lib/os/env_unsafe`). `neotales.os.env` is now pure Blood. Pure dependents that previously needed FFI only through `neotales.os.env` no longer propagate it: `neotales.aws.auth`, `neotales.aws.s3`, `neotales.azure.auth`, `neotales.gcp.auth`, `neotales.docker.compose`, and `neotales.exec_script` no longer declare `allow_ffi: true` for that path. Consumers that need the unsafe functions must depend on `neotales.os.env.unsafe` directly and grant `allow_ffi: true`.

### Packaging

- Declared explicit `version: "0.0.3"` in all 79 `lib/**/package.blood` manifests.
- Enforced uniform explicit versions in `eng/check-dep-caps.vts` (Invariant 4): every package must declare a non-empty `version: "<semver>"` and all workspace packages must share the same version string. The check runs in CI with its `--self-test` suite.

### Documentation

- Updated all `blood pkg add` install commands to include `--name neotales.<...>` matching the package name in its manifest, keeping `--allow-ffi` on packages that require FFI.
- Documented the required root `workspace.blood` grant for `neotales.db.sqlite`: `Grant { via: ["neotales.db.sqlite", "bsqlite"], caps: [.Clock, .Fs, .Stdio] }`.
- Documented upstream `bsqlite` SQLite subset limits (`WITH RECURSIVE`, `CREATE TEMP TABLE`) in the `neotales.db.sqlite` README.

## v0.0.2

### Packaging

- Aligned runtime `Dep` capability grants across all workspace manifests: `neotales.crypto` (`.Random`), `neotales.uuid` (`.Random`, `.Clock`), `neotales.exec` (including `.Scheduler`), and `allow_ffi: true` propagation where a dependency requires FFI.
- Added `eng/check-dep-caps.vts` as a CI gate in `.github/workflows/ci.yml`, covering incoming-edge caps consistency, transitive caps closure, and transitive `allow_ffi` closure.

### Fixes

- Fixed cross-OS tests in `neotales.linux.keyring`, `neotales.vaults`, and `neotales.win.acl`.

## v0.0.1

### Packaging

- Added explicit `caps` on the `neotales.exec_script` and `neotales.run_script` sibling edges in their manifests.

## v0.0.0

Initial 78-package tagged baseline. Breaking changes from the pre-tag `vendor/blood` snapshots are listed below.

### Breaking changes: `fails {}` additions

- `neotales.db`: added `fails {}` to `Value.to_literal`, `migration_lock_sql`, `migration_unlock_sql`, and `split_mssql_batches`.
- `neotales.amqp`: added `fails {}` to `plain_sasl_response`.

### Breaking changes: `move` and `mut` signature changes

- `neotales.args`: `Args.from_vec(move values)`.
- `neotales.exec`: `Pipeline.pipe(move cmd)`.
- `neotales.amqp`: `AmqpFrame.new` takes `move payload`; `AmqpConnection.config` takes `mut`.

### Breaking changes: `neotales.nats` removals and stricter parsing

- Removed `append_bytes`, `parse_json_wire_bytes`, and `json_wire_is_list`.
- `json_wire_str` and `json_wire_u64` no longer coerce across types.
- The wire decoder enforces strict UTF-8, CRLF, and header caps.

### Capability expansions

- `neotales.exec.Pipeline.{run,output}` added `std.sys.Clock` (and `.Scheduler`).
- `neotales.nats.NatsClient.connect` added `std.sys.Dns`.
