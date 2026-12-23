# neotales/blood

Blood workspace monorepo for Neotales libraries under [`lib/`](lib/README.md).

## Packages

| Package | Tests | Purpose |
| --- | ---: | --- |
| [`args`](lib/args/README.md) | 31 | Split/join, parse CLI arguments, edit argument vectors, and splat options |
| [`asn1`](lib/asn1/README.md) | 11 | Strict DER encoding/decoding and PEM |
| [`crypto`](lib/crypto/README.md) | 21 | AES, PBKDF2, P-256/P-384 ECDSA |
| [`dotenv`](lib/dotenv/README.md) | 41 | Parse, edit, diagnose, and render dotenv documents |
| [`env`](lib/env/README.md) | 47 | Expand templates, manage environments/PATH, render shell diffs |
| [`exec`](lib/exec/README.md) | 21 | Run commands/pipelines and find executables |
| [`exec_script`](lib/exec_script/README.md) | 24 | Parse and run a constrained shell-like language |
| [`run_scripts`](lib/run_scripts/README.md) | 19 | Build runtime commands and manage temporary scripts |
| [`x509`](lib/x509/README.md) | 11 | Build and inspect certificates, CSRs, CRLs, and key containers |

Counts are the current `test` blocks in package `src/` files; run `blood test`
for the actual test result.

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
blood pkg add github:neotales/blood@v0.1.0 --path lib/args
```

The resulting manifest dependency is `Dep { name: "args" }`. Substitute one of
the package paths in the table above to add a different library; see its README
for package-specific dependencies and examples.

For example, add `args` with the command above using `--path lib/args`. The
package's manifest then contains a dependency such as:

```blood
Dep { name: "args" }
```

Then import its package namespace from Blood source and consult the linked
package README for its API and runnable examples.
