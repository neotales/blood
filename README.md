# neotales/blood

Blood workspace monorepo for Neotales libraries under [`lib/`](lib/README.md).
The workspace root declares `members: ["lib/**"]`, so nested packages (for
example `lib/os/env`) are members too. Every package is named
`neotales.*` in its `package.blood` manifest and declares the matching
dotted `namespace` in its sources.

## Packages

| Package | Path | Tests | Purpose |
| --- | --- | ---: | --- |
| [`neotales.args`](lib/args/README.md) | `lib/args` | 33 | Split/join, parse CLI arguments, edit argument vectors, and splat options |
| [`neotales.asn1`](lib/asn1/README.md) | `lib/asn1` | 11 | Strict DER encoding/decoding and PEM |
| [`neotales.crypto`](lib/crypto/README.md) | `lib/crypto` | 41 | AES, PBKDF2, P-256/P-384/P-521 ECDSA, RSA, ML-DSA |
| [`neotales.dotenv`](lib/dotenv/README.md) | `lib/dotenv` | 43 | Parse, edit, diagnose, and render dotenv documents |
| [`neotales.exec`](lib/exec/README.md) | `lib/exec` | 27 | Run commands/pipelines and find executables |
| [`neotales.exec_script`](lib/exec_script/README.md) | `lib/exec_script` | 23 | Parse and run a constrained shell-like language |
| [`neotales.gotmpl`](lib/gotmpl/README.md) | `lib/gotmpl` | 28 | Go `text/template`-compatible lexer, parser, and renderer |
| [`neotales.run_script`](lib/run_script/README.md) | `lib/run_script` | 20 | Build runtime commands and manage temporary scripts |
| [`neotales.sprig`](lib/sprig/README.md) | `lib/sprig` | 13 | Sprig-compatible template helpers for `neotales.gotmpl` |
| [`neotales.ssh`](lib/ssh/README.md) | `lib/ssh` | 18 | Pure-Blood SSH-2: wire codec, transport, auth, channels, SFTP/SCP |
| [`neotales.x509`](lib/x509/README.md) | `lib/x509` | 19 | Build and inspect certificates, CSRs, CRLs, and key containers |
| [`neotales.os`](lib/os/elevated/README.md) | `lib/os/elevated` | 8 | Whether the current process runs with administrative rights |
| [`neotales.os.env`](lib/os/env/README.md) | `lib/os/env` | 63 | Expand templates, manage environments/PATH, render shell diffs |
| [`neotales.os.keyring`](lib/os/keyring/README.md) | `lib/os/keyring` | 16 | Unified keyring over the Windows, Linux, and macOS native stores |
| [`neotales.os.user`](lib/os/user/README.md) | `lib/os/user` | 7 | User and group account lookups |
| [`neotales.linux.libsecret`](lib/linux/libsecret/README.md) | `lib/linux/libsecret` | 12 | Linux Secret Service / GNOME Keyring access |
| [`neotales.darwin.keychain`](lib/darwin/keychain/README.md) | `lib/darwin/keychain` | 14 | macOS Keychain access |
| [`neotales.win.acl`](lib/win/acl/README.md) | `lib/win/acl` | 10 | Windows filesystem ACL (DACL/SDDL) management |
| [`neotales.win.cred`](lib/win/cred/README.md) | `lib/win/cred` | 13 | Windows Credential Manager access |

Counts are the tests `blood test` lists for each package; run `blood test`
for the actual test result.

## Repository layout

- [`workspace.blood`](workspace.blood): root Blood workspace (`members: ["lib/**"]`).
- [`lib/`](lib/README.md): Blood library packages, nested by area (`lib/os/…`,
  `lib/linux/…`, `lib/darwin/…`, `lib/win/…`) or top-level (`lib/args`, …),
  each with a `package.blood` declaring its `neotales.*` name.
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
# Create a new library package under lib/ (nested paths are members too)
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

The resulting manifest dependency is `Dep { name: "neotales.args" }`. Substitute one of
the package paths in the table above to add a different library; see its README
for package-specific dependencies and examples.

For example, add `neotales.os.env` with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/os/env
```

The package's manifest then contains a dependency such as:

```blood
Dep { name: "neotales.os.env" }
```

Then import its package namespace (`neotales.os.env.*`) from Blood source and
consult the linked package README for its API and runnable examples.
