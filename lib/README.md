# Libraries (`lib/*`)

Workspace member packages in `neotales/blood`. Every directory under `lib/` with a `package.blood` is automatically included by the root [`workspace.blood`](../workspace.blood).

| Package | Path | Deps | Description |
| --- | --- | --- | --- |
| `args` | [`lib/args`](args/README.md) | none | Split, join, parse, and splat CLI arguments (port of `neotales/rs-args`) |
| `asn1` | [`lib/asn1`](asn1/README.md) | none | Strict ASN.1 DER reader/writer, OIDs, RFC 5280 time, and RFC 7468 PEM |
| `crypto` | [`lib/crypto`](crypto/README.md) | none | AES-128/256 block/CBC/CTR, PBKDF2-HMAC-SHA256/512, NIST P-256 & P-384 ECDSA (RFC 6979) |
| `dotenv` | [`lib/dotenv`](dotenv/README.md) | none | Structure-preserving in-memory dotenv parser/editor/renderer (port of `neotales/rs-dotenv`) |
| `env` | [`lib/env`](env/README.md) | none | Bounded template expansion, platform-aware `Environment`/PATH, `EnvDiff`, 6-shell rendering (port of `neotales/rs-env`) |
| `exec` | [`lib/exec`](exec/README.md) | `args` | Process commands, pipelines, captured output, and executable lookup |
| `exec_script` | [`lib/exec_script`](exec_script/README.md) | `args`, `dotenv`, `env`, `exec` | Shell-like script parser and runner |
| `run_scripts` | [`lib/run_scripts`](run_scripts/README.md) | `exec` | Runtime-specific commands for scripts, with managed temporary files |
| `x509` | [`lib/x509`](x509/README.md) | `asn1`, `crypto` | X.509 v3 certificates, `Issuer`, PKCS#10 CSRs, v2 CRLs, PKCS#8 (plain & encrypted), PKCS#12/PFX, OpenSSH public keys |

> **Pre-alpha notice:** `crypto` and `x509` (along with Blood's own `std.crypto`) are unaudited and not constant-time — do not use them in production.

## Quick start

From a Blood project, add a package with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/args
```

The dependency entry is `Dep { name: "args" }`; then use the `args` namespace.
See [args](args/README.md) for parsing, quoting, and command-argument examples.

## Test inventory

Test counts below are the `test` blocks currently in each package's `src/`
files; `blood test` remains the authoritative workspace test command.

| Package | Tests | Focus |
| --- | ---: | --- |
| [`args`](args/README.md) | 31 | quoting, parsing, argument edits, splatting |
| [`asn1`](asn1/README.md) | 11 | strict DER and PEM |
| [`crypto`](crypto/README.md) | 21 | AES, PBKDF2, P-256/P-384 |
| [`dotenv`](dotenv/README.md) | 41 | parsing, diagnostics, document edits, rendering |
| [`env`](env/README.md) | 47 | expansion, environment/path changes, shell output |
| [`exec`](exec/README.md) | 21 | commands, pipelines, executable search |
| [`exec_script`](exec_script/README.md) | 24 | parsing and script evaluation |
| [`run_scripts`](run_scripts/README.md) | 19 | runtime command construction and temp scripts |
| [`x509`](x509/README.md) | 11 | certificates, requests, revocation, key formats |

## Adding a new library

```sh
blood new lib/<name> --lib
blood check
blood test
blood lint
```

## Consuming from another Blood project

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/<name>
```
