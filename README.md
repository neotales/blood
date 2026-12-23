# neotales/blood

Blood workspace monorepo for Neotales libraries under [`lib/`](lib/README.md).

## Packages

| Package | Description |
| --- | --- |
| [`lib/args`](lib/args/README.md) | Split, join, parse, and splat CLI arguments (`neotales/rs-args` port) |
| [`lib/asn1`](lib/asn1/README.md) | Strict ASN.1 DER reader/writer, OIDs, RFC 5280 time, and RFC 7468 PEM |
| [`lib/crypto`](lib/crypto/README.md) | AES-128/256 (block/CBC/CTR), PBKDF2-HMAC-SHA256/512, P-256 & P-384 ECDSA (RFC 6979) |
| [`lib/dotenv`](lib/dotenv/README.md) | Structure-preserving in-memory dotenv parser, editor, and renderer (`neotales/rs-dotenv` port) |
| [`lib/env`](lib/env/README.md) | Bounded template expansion, `Environment`/PATH, `EnvDiff`, 6-shell rendering (`neotales/rs-env` port) |
| [`lib/x509`](lib/x509/README.md) | X.509 v3 PKI, `Issuer`, PKCS#10 CSRs, CRLs, plain & encrypted PKCS#8, PKCS#12/PFX, OpenSSH public keys |

## Repository layout

- [`workspace.blood`](workspace.blood): root Blood workspace (`members: ["lib/*"]`).
- [`lib/`](lib/README.md): Blood library packages (`lib/<name>/package.blood`).
- [`eng/`](eng/update-blood.vts): workspace automation scripts (VaelJS `.vts`/`.ts`).
- [`.github/workflows/ci.yml`](.github/workflows/ci.yml): SHA-pinned CI running `blood check`, `blood test`, `blood lint`, and action-pin verification.
- [`AGENTS.md`](AGENTS.md): repository conventions and Blood agent workflow.
- [`LICENSE.md`](LICENSE.md): MIT license.

## Blood toolchain

Blood (`https://github.com/anomalyco/blood`) is early pre-alpha with no backward compatibility before 1.0.

```sh
# Install or update Blood (~/.blood) and symlink binaries into ~/.local/bin
./eng/update-blood.vts
# or via VaelJS tasks:
vjs update:blood
vjs check:blood

# Check installed version and built-in guide
blood --version
blood guide
```

## Working in the workspace

```sh
# Create a new library package under lib/
blood new lib/<name> --lib

# Inner loop
blood test

# Finish gate
blood check && blood lint
```

## Consuming a library from another project

Blood has no central registry; libraries are consumed directly from Git tags via `--path`:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/<name>
```
