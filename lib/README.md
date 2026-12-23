# Libraries (`lib/**`)

Workspace member packages in `neotales/blood`. The root
[`workspace.blood`](../workspace.blood) declares `members: ["lib/**"]`, so
every directory under `lib/` with a `package.blood` — including nested
platform groups such as `lib/os/env` — is a workspace member. Each package
declares a `neotales.*` name in `package.blood` and the matching dotted
`namespace` in its sources.

| Package | Path | Deps | Description |
| --- | --- | --- | --- |
| `neotales.args` | [`lib/args`](args/README.md) | none | Split, join, parse, and splat CLI arguments (port of `neotales/rs-args`) |
| `neotales.asn1` | [`lib/asn1`](asn1/README.md) | none | Strict ASN.1 DER reader/writer, OIDs, RFC 5280 time, and RFC 7468 PEM |
| `neotales.crypto` | [`lib/crypto`](crypto/README.md) | none | AES-128/256 block/CBC/CTR, PBKDF2-HMAC-SHA256/512, NIST P-256, P-384 & P-521 ECDSA (RFC 6979), RSA, ML-DSA |
| `neotales.dotenv` | [`lib/dotenv`](dotenv/README.md) | none | Structure-preserving in-memory dotenv parser/editor/renderer (port of `neotales/rs-dotenv`) |
| `neotales.os.env` | [`lib/os/env`](os/env/README.md) | none | Bounded template expansion, platform-aware `Environment`/PATH, `EnvDiff`, 6-shell rendering (port of `neotales/rs-env`) |
| `neotales.exec` | [`lib/exec`](exec/README.md) | `neotales.args` | Process commands, pipelines, captured output, and executable lookup |
| `neotales.exec_script` | [`lib/exec_script`](exec_script/README.md) | `neotales.args`, `neotales.dotenv`, `neotales.os.env`, `neotales.exec` | Shell-like script parser and runner |
| `neotales.run_script` | [`lib/run_script`](run_script/README.md) | `neotales.exec` | Runtime-specific commands for scripts, with managed temporary files |
| `neotales.x509` | [`lib/x509`](x509/README.md) | `neotales.asn1`, `neotales.crypto` | X.509 v3 certificates, `Issuer`, PKCS#10 CSRs, v2 CRLs, PKCS#8 (plain & encrypted), PKCS#12/PFX, OpenSSH public keys |
| `neotales.gotmpl` | [`lib/gotmpl`](gotmpl/README.md) | none | Go `text/template`-compatible lexer, parser, and renderer with resource limits |
| `neotales.sprig` | [`lib/sprig`](sprig/README.md) | `neotales.gotmpl` | Sprig-compatible template helpers (strings, defaults, math, lists, dicts, encodings, paths) |
| `neotales.ssh` | [`lib/ssh`](ssh/README.md) | `neotales.crypto`, `neotales.asn1` | Pure-Blood SSH-2: wire codec, packet transport and key exchange, host keys, `known_hosts`, auth, session channels, SFTP v3, SCP |
| `neotales.os` | [`lib/os/elevated`](os/elevated/README.md) | none (FFI) | Whether the current process runs with administrative rights (`Elevation` service, `Sys` extern surface) |
| `neotales.os.user` | [`lib/os/user`](os/user/README.md) | none (FFI) | User and group account lookups through the `UserDb` service (port of Go `os/user`) |
| `neotales.os.keyring` | [`lib/os/keyring`](os/keyring/README.md) | `neotales.win.cred`, `neotales.linux.libsecret`, `neotales.darwin.keychain` (all `allow_ffi: true`) | Unified `(service, account)` keyring over the Windows, Linux, and macOS native stores, plus a deterministic in-memory layer |
| `neotales.linux.libsecret` | [`lib/linux/libsecret`](linux/libsecret/README.md) | none (FFI) | Linux Secret Service / GNOME Keyring access (`SecretStore` service) |
| `neotales.darwin.keychain` | [`lib/darwin/keychain`](darwin/keychain/README.md) | none (FFI) | macOS Keychain access (`KeychainStore` service) |
| `neotales.win.cred` | [`lib/win/cred`](win/cred/README.md) | none (FFI) | Windows Credential Manager access (`WinCredStore` service) |
| `neotales.win.acl` | [`lib/win/acl`](win/acl/README.md) | none (FFI) | Windows filesystem ACL (DACL/SDDL) management |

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
(419 tests).

| Package | Tests | Focus |
| --- | ---: | --- |
| [`neotales.args`](args/README.md) | 33 | quoting, parsing, argument edits, splatting |
| [`neotales.asn1`](asn1/README.md) | 11 | strict DER and PEM |
| [`neotales.crypto`](crypto/README.md) | 41 | AES, PBKDF2, P-256/P-384/P-521, RSA, ML-DSA |
| [`neotales.dotenv`](dotenv/README.md) | 43 | parsing, diagnostics, document edits, rendering |
| [`neotales.os.env`](os/env/README.md) | 63 | expansion, environment/path changes, shell output |
| [`neotales.exec`](exec/README.md) | 27 | commands, pipelines, executable search |
| [`neotales.exec_script`](exec_script/README.md) | 23 | parsing and script evaluation |
| [`neotales.run_script`](run_script/README.md) | 20 | runtime command construction and temp scripts |
| [`neotales.x509`](x509/README.md) | 19 | certificates, requests, revocation, key formats |
| [`neotales.gotmpl`](gotmpl/README.md) | 28 | template parsing and rendering |
| [`neotales.sprig`](sprig/README.md) | 13 | Sprig helper dispatch |
| [`neotales.ssh`](ssh/README.md) | 18 | transport, auth, channels, SFTP/SCP |
| [`neotales.os`](os/elevated/README.md) | 8 | elevation checks via the native surface and mocks |
| [`neotales.os.user`](os/user/README.md) | 7 | user/group lookups and the in-memory `UserDb.Mock` |
| [`neotales.os.keyring`](os/keyring/README.md) | 16 | unified keyring over the three native stores and memory layer |
| [`neotales.linux.libsecret`](linux/libsecret/README.md) | 12 | secret store/search/clear and the in-memory store |
| [`neotales.darwin.keychain`](darwin/keychain/README.md) | 14 | keychain items and the in-memory store |
| [`neotales.win.cred`](win/cred/README.md) | 13 | credential read/write/enumerate and the in-memory store |
| [`neotales.win.acl`](win/acl/README.md) | 10 | SDDL builders/parsers and DACL privacy checks |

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
