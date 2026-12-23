# neotales/blood

Blood workspace monorepo for Neotales libraries under [`lib/`](lib/README.md).
The workspace root declares `members: ["lib/**"]`, so nested packages (for
example `lib/os/env`) are members too. Every package is named
`neotales.*` in its `package.blood` manifest and declares the matching
dotted `namespace` in its sources.

## Packages

| Package | Path | Tests | Purpose |
| --- | --- | ---: | --- |
| [`neotales.args`](lib/args/README.md) | `lib/args` | 33 | CLI argument parsing and editing |
| [`neotales.asn1`](lib/asn1/README.md) | `lib/asn1` | 11 | Strict DER and PEM |
| [`neotales.crypto`](lib/crypto/README.md) | `lib/crypto` | 41 | AES, PBKDF2, ECDSA, RSA, and ML-DSA |
| [`neotales.db`](lib/db/api/README.md) | `lib/db/api` | 15 | Unified database values, queries, transactions, pools, and service API |
| [`neotales.db.postgres`](lib/db/postgres/README.md) | `lib/db/postgres` | 18 | PostgreSQL v3 wire-protocol client, including a TCP client and live container tests |
| [`neotales.db.sqlite`](lib/db/sqlite/README.md) | `lib/db/sqlite` | 13 | SQLite backend for the unified database API |
| [`neotales.docker`](lib/docker/engine/README.md) | `lib/docker/engine` | 18 | Docker Engine API models, stream demux, and mockable service |
| [`neotales.docker.bake`](lib/docker/bake/README.md) | `lib/docker/bake` | 22 | Docker Bake parsing and build plans |
| [`neotales.docker.buildkit`](lib/docker/buildkit/README.md) | `lib/docker/buildkit` | 22 | BuildKit solve contract and fixture |
| [`neotales.docker.compose`](lib/docker/compose/README.md) | `lib/docker/compose` | 26 | Compose v2 builders, multi-file merge, env files, and profiles |
| [`neotales.docker.oci`](lib/docker/oci/README.md) | `lib/docker/oci` | 22 | OCI image references, digests, and registry policy |
| [`neotales.dotenv`](lib/dotenv/README.md) | `lib/dotenv` | 43 | Parse, edit, diagnose, and render dotenv documents |
| [`neotales.exec`](lib/exec/README.md) | `lib/exec` | 29 | Run commands and find executables |
| [`neotales.exec_script`](lib/exec_script/README.md) | `lib/exec_script` | 24 | Constrained shell-like script language |
| [`neotales.gotmpl`](lib/gotmpl/README.md) | `lib/gotmpl` | 30 | Go template lexer, parser, and renderer |
| [`neotales.ospm`](lib/ospm/facade/README.md) | `lib/ospm/facade` | 16 | Unified manager facade and host detection |
| [`neotales.ospm.archives`](lib/ospm/archives/README.md) | `lib/ospm/archives` | 21 | Verified archives, safe extraction commands, and release recipes |
| [`neotales.ospm.core`](lib/ospm/core/README.md) | `lib/ospm/core` | 23 | Validated package-manager types and shared errors |
| [`neotales.ospm.lang_tools`](lib/ospm/lang_tools/README.md) | `lib/ospm/lang_tools` | 12 | Language tool managers |
| [`neotales.ospm.linux`](lib/ospm/linux/README.md) | `lib/ospm/linux` | 12 | Linux system package managers |
| [`neotales.ospm.unix`](lib/ospm/unix/README.md) | `lib/ospm/unix` | 7 | Unix and BSD package managers |
| [`neotales.ospm.windows`](lib/ospm/windows/README.md) | `lib/ospm/windows` | 7 | Windows package managers and installers |
| [`neotales.os`](lib/os/elevated/README.md) | `lib/os/elevated` | 8 | Process elevation |
| [`neotales.os.env`](lib/os/env/README.md) | `lib/os/env` | 63 | Environment and PATH management |
| [`neotales.os.keyring`](lib/os/keyring/README.md) | `lib/os/keyring` | 16 | Cross-platform keyring |
| [`neotales.os.user`](lib/os/user/README.md) | `lib/os/user` | 7 | User and group lookups |
| [`neotales.run_script`](lib/run_script/README.md) | `lib/run_script` | 23 | Runtime commands and temporary scripts |
| [`neotales.sprig`](lib/sprig/README.md) | `lib/sprig` | 30 | Sprig-compatible template helpers |
| [`neotales.ssh`](lib/ssh/README.md) | `lib/ssh` | 32 | Wire-compatible SSH-2, TCP client, channels, SFTP, and SCP |
| [`neotales.test_containers_lite`](lib/test_containers_lite/README.md) | `lib/test_containers_lite` | 9 | Lightweight Docker CLI integration-test containers |
| [`neotales.x509`](lib/x509/README.md) | `lib/x509` | 22 | Certificates, CSRs, CRLs, and key containers |
| [`neotales.darwin.keychain`](lib/darwin/keychain/README.md) | `lib/darwin/keychain` | 14 | macOS Keychain access |
| [`neotales.linux.libsecret`](lib/linux/libsecret/README.md) | `lib/linux/libsecret` | 12 | Linux Secret Service access |
| [`neotales.win.accounts`](lib/win/accounts/README.md) | `lib/win/accounts` | 10 | Windows local users and groups |
| [`neotales.win.acl`](lib/win/acl/README.md) | `lib/win/acl` | 15 | Windows filesystem ACL management |
| [`neotales.win.cred`](lib/win/cred/README.md) | `lib/win/cred` | 13 | Windows Credential Manager |
| [`neotales.win.reg`](lib/win/reg/README.md) | `lib/win/reg` | 10 | Windows Registry |
| [`neotales.win.scheduler`](lib/win/scheduler/README.md) | `lib/win/scheduler` | 14 | Windows Task Scheduler |
| [`neotales.win.service`](lib/win/service/README.md) | `lib/win/service` | 9 | Windows Service Control Manager |


Counts are the tests `blood test` lists for each package; run `blood test`
for the actual test result. Deferred database backends are tracked in [`lib/db/TODO.md`](lib/db/TODO.md).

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
