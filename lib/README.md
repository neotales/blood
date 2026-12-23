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
| `neotales.crypto` | [`lib/crypto`](crypto/README.md) | none | AES, PBKDF2, ECDSA, RSA, and ML-DSA |
| `neotales.db` | [`lib/db/api`](db/api/README.md) | none | Unified database values, queries, transactions, pools, and service API |
| `neotales.db.postgres` | [`lib/db/postgres`](db/postgres/README.md) | neotales.db, neotales.crypto | PostgreSQL v3 wire-protocol client |
| `neotales.db.sqlite` | [`lib/db/sqlite`](db/sqlite/README.md) | neotales.db, bsqlite | Pure-Blood SQLite 3 backend via `bsqlite`, supporting real `.db` files and `:memory:`, WAL, and transactions |
| `neotales.docker` | [`lib/docker/engine`](docker/engine/README.md) | none (FFI) | Docker Engine API models and mockable service |
| `neotales.docker.bake` | [`lib/docker/bake`](docker/bake/README.md) | none | Docker Bake parsing and build plans |
| `neotales.docker.buildkit` | [`lib/docker/buildkit`](docker/buildkit/README.md) | none | BuildKit solve contract and fixture |
| `neotales.docker.compose` | [`lib/docker/compose`](docker/compose/README.md) | neotales.os.env | Compose v2 builders and parsers |
| `neotales.docker.oci` | [`lib/docker/oci`](docker/oci/README.md) | none | OCI image references, digests, and registry policy |
| `neotales.dotenv` | [`lib/dotenv`](dotenv/README.md) | none | Parse, edit, diagnose, and render dotenv documents |
| `neotales.exec` | [`lib/exec`](exec/README.md) | neotales.args | Run commands and find executables |
| `neotales.exec_script` | [`lib/exec_script`](exec_script/README.md) | neotales.args, neotales.dotenv, neotales.os.env, neotales.exec | Constrained shell-like script language |
| `neotales.gotmpl` | [`lib/gotmpl`](gotmpl/README.md) | none | Go template lexer, parser, and renderer |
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
(772 tests across 39 packages).

| Package | Tests | Focus |
| --- | ---: | --- |
| [`neotales.args`](args/README.md) | 33 | CLI argument parsing and editing |
| [`neotales.asn1`](asn1/README.md) | 11 | Strict DER and PEM |
| [`neotales.crypto`](crypto/README.md) | 41 | AES, PBKDF2, ECDSA, RSA, and ML-DSA |
| [`neotales.db`](db/api/README.md) | 15 | Unified database values, queries, transactions, pools, and service API |
| [`neotales.db.postgres`](db/postgres/README.md) | 18 | PostgreSQL v3 wire-protocol client, TCP client, and live container tests |
| [`neotales.db.sqlite`](db/sqlite/README.md) | 13 | Pure-Blood SQLite 3 backend via `bsqlite`, supporting real `.db` files and `:memory:`, WAL, and transactions |
| [`neotales.docker`](docker/engine/README.md) | 18 | Docker Engine API, stream demux, and live container tests |
| [`neotales.docker.bake`](docker/bake/README.md) | 22 | Docker Bake parsing and build plans |
| [`neotales.docker.buildkit`](docker/buildkit/README.md) | 22 | BuildKit solve contract and fixture |
| [`neotales.docker.compose`](docker/compose/README.md) | 26 | Compose v2 builders, multi-file merge, env files, and profiles |
| [`neotales.docker.oci`](docker/oci/README.md) | 22 | OCI image references, digests, and registry policy |
| [`neotales.dotenv`](dotenv/README.md) | 43 | Parse, edit, diagnose, and render dotenv documents |
| [`neotales.exec`](exec/README.md) | 29 | Run commands and find executables |
| [`neotales.exec_script`](exec_script/README.md) | 24 | Constrained shell-like script language |
| [`neotales.gotmpl`](gotmpl/README.md) | 30 | Go template lexer, parser, and renderer |
| [`neotales.ospm`](ospm/facade/README.md) | 16 | Unified manager facade and host detection |
| [`neotales.ospm.archives`](ospm/archives/README.md) | 21 | Verified archives, safe extraction commands, and release recipes |
| [`neotales.ospm.core`](ospm/core/README.md) | 23 | Validated package-manager types and shared errors |
| [`neotales.ospm.lang_tools`](ospm/lang_tools/README.md) | 12 | Language tool managers |
| [`neotales.ospm.linux`](ospm/linux/README.md) | 12 | Linux system package managers |
| [`neotales.ospm.unix`](ospm/unix/README.md) | 7 | Unix and BSD package managers |
| [`neotales.ospm.windows`](ospm/windows/README.md) | 7 | Windows package managers and installers |
| [`neotales.os`](os/elevated/README.md) | 8 | Process elevation |
| [`neotales.os.env`](os/env/README.md) | 63 | Environment and PATH management |
| [`neotales.os.keyring`](os/keyring/README.md) | 16 | Cross-platform keyring |
| [`neotales.os.user`](os/user/README.md) | 7 | User and group lookups |
| [`neotales.run_script`](run_script/README.md) | 23 | Runtime commands and temporary scripts |
| [`neotales.sprig`](sprig/README.md) | 30 | Sprig-compatible template helpers |
| [`neotales.ssh`](ssh/README.md) | 32 | Wire-compatible SSH-2, TCP client, channels, SFTP, and SCP |
| [`neotales.test_containers_lite`](test_containers_lite/README.md) | 9 | Docker CLI test-container harness |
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
