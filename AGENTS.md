# neotales/blood

This repository is a Blood workspace monorepo (`workspace.blood` with `members: ["lib/**"]`).

## Default branch

This repo uses `dev` as the default branch, not `main`. Push new commits to `dev`. Do not open a `main` branch unless a published URL already depends on it.

CI runs on every branch, not only `dev`.

## Canonical standards

Public canonical standards live in [`neotales/docs`](https://github.com/neotales/docs/blob/dev/standards/README.md):
[CI/CD](https://github.com/neotales/docs/blob/dev/standards/ci-cd.md),
[Git](https://github.com/neotales/docs/blob/dev/standards/git.md),
[repository layout](https://github.com/neotales/docs/blob/dev/standards/repo-layout.md), and
[scripting](https://github.com/neotales/docs/blob/dev/standards/scripting.md).
Link to them rather than copying them; local rules may be stricter but must not contradict them.

## Layout

- `workspace.blood`: root Blood workspace (`members: ["lib/**"]`) including all packages under `lib/`, nested or not.
- `lib/<name>/` or `lib/<group>/<name>/`: Blood library packages (each with `package.blood`, `src/`, and tests). Groups include `lib/db/`, `lib/docker/`, `lib/ospm/`, and platform areas `lib/os/`, `lib/linux/`, `lib/darwin/`, and `lib/win/`.
- `lib/test_containers_lite/`: lightweight Docker CLI integration-test harness, depending on `neotales.exec`; provides `ContainerRequest`, `RunningContainer`, `is_available`, and the `postgres_request`, `dind_request`, and `alpine_cmd_request` recipes.
- `docs/`: shared documentation.
- `eng/`: shared automation scripts (VaelJS `.vts`/`.ts`).
- `.blood/` store directories are ignored; never commit them.

## Package naming

Every package uses a `neotales.*` name: the manifest declares
`Package { name: "neotales.<...>" }`, source files declare the matching
dotted `namespace neotales.<...>;`, and cross-package references use the
full dotted qualifier (for example `neotales.os.env.Environment`).
Segments use snake_case (underscores where words join); never use hyphens
in these identifiers. The directory mirrors the namespace, with platform
packages nested under their platform group:

| Path | Package / namespace |
| --- | --- |
| `lib/args/` | `neotales.args` |
| `lib/asn1/` | `neotales.asn1` |
| `lib/age/` | `neotales.age` |
| `lib/audit/` | `neotales.audit` |
| `lib/audit/web/` | `neotales.audit.web` |
| `lib/auth/` | `neotales.auth` |
| `lib/auth/oidc/` | `neotales.auth.oidc` |
| `lib/auth/web/` | `neotales.auth.web` |
| `lib/auth/webauthn/` | `neotales.auth.webauthn` |
| `lib/aws/auth/` | `neotales.aws.auth` |
| `lib/aws/s3/` | `neotales.aws.s3` |
| `lib/azure/auth/` | `neotales.azure.auth` |
| `lib/cbor/` | `neotales.cbor` |
| `lib/clickhouse/` | `neotales.clickhouse` |
| `lib/config/` | `neotales.config` |
| `lib/config/web/` | `neotales.config.web` |
| `lib/crypto/` | `neotales.crypto` |
| `lib/crypto/aescbc/` | `neotales.crypto.aescbc` |
| `lib/crypto/aesgcm/` | `neotales.crypto.aesgcm` |
| `lib/crypto/awslc/` | `neotales.crypto.awslc` |
| `lib/db/api/` | `neotales.db` |
| `lib/db/postgres/` | `neotales.db.postgres` |
| `lib/db/sqlite/` | `neotales.db.sqlite` |
| `lib/db/clickhouse/` | `neotales.db.clickhouse` |
| `lib/db/d1/` | `neotales.db.d1` |
| `lib/db/libsql/` | `neotales.db.libsql` |
| `lib/db/mssql/` | `neotales.db.mssql` |
| `lib/db/mysql/` | `neotales.db.mysql` |
| `lib/d1/` | `neotales.d1` |
| `lib/docker/engine/` | `neotales.docker` |
| `lib/docker/bake/` | `neotales.docker.bake` |
| `lib/docker/buildkit/` | `neotales.docker.buildkit` |
| `lib/docker/compose/` | `neotales.docker.compose` |
| `lib/docker/oci/` | `neotales.docker.oci` |
| `lib/dotenv/` | `neotales.dotenv` |
| `lib/exec/` | `neotales.exec` |
| `lib/exec_script/` | `neotales.exec_script` |
| `lib/gotmpl/` | `neotales.gotmpl` |
| `lib/gcp/auth/` | `neotales.gcp.auth` |
| `lib/keepass/` | `neotales.keepass` |
| `lib/ldap/` | `neotales.ldap` |
| `lib/libsql/` | `neotales.libsql` |
| `lib/mssql/` | `neotales.mssql` |
| `lib/mysql/` | `neotales.mysql` |
| `lib/notifications/` | `neotales.notifications` |
| `lib/run_script/` | `neotales.run_script` |
| `lib/sprig/` | `neotales.sprig` |
| `lib/ssh/` | `neotales.ssh` |
| `lib/test_containers_lite/` | `neotales.test_containers_lite` |
| `lib/tls/awslc/` | `neotales.tls.awslc` |
| `lib/vaults/` | `neotales.vaults` |
| `lib/web/` | `neotales.web` |
| `lib/x509/` | `neotales.x509` |
| `lib/xmldsig/` | `neotales.xmldsig` |
| `lib/os/elevated/` | `neotales.os` |
| `lib/os/env/` | `neotales.os.env` |
| `lib/os/env_unsafe/` | `neotales.os.env.unsafe` |
| `lib/os/keyring/` | `neotales.os.keyring` |
| `lib/os/user/` | `neotales.os.user` |
| `lib/ospm/facade/` | `neotales.ospm` |
| `lib/ospm/archives/` | `neotales.ospm.archives` |
| `lib/ospm/core/` | `neotales.ospm.core` |
| `lib/ospm/lang_tools/` | `neotales.ospm.lang_tools` |
| `lib/ospm/linux/` | `neotales.ospm.linux` |
| `lib/ospm/unix/` | `neotales.ospm.unix` |
| `lib/ospm/windows/` | `neotales.ospm.windows` |
| `lib/linux/libsecret/` | `neotales.linux.libsecret` |
| `lib/darwin/keychain/` | `neotales.darwin.keychain` |
| `lib/win/acl/` | `neotales.win.acl` |
| `lib/win/accounts/` | `neotales.win.accounts` |
| `lib/win/cred/` | `neotales.win.cred` |
| `lib/win/reg/` | `neotales.win.reg` |
| `lib/win/scheduler/` | `neotales.win.scheduler` |
| `lib/win/service/` | `neotales.win.service` |

## Blood skill & workflow

- **Use the `blood` skill** before writing, editing, testing, or debugging Blood code in this repo. If it is not loaded in your agent's skill list, read upstream [`skills/blood/SKILL.md`](https://github.com/anomalyco/blood/blob/HEAD/skills/blood/SKILL.md) (and `blood guide`).
- Blood (`anomalyco/blood`) is pre-alpha with no backward compatibility before 1.0. Blood's crypto and TLS packages are unaudited and must not be used in production.
- **Inner loop:** edit `.blood` files, then run `blood test` (incremental; skips unaffected tests).
- **Finish gate:** run `blood check` and `blood lint` (plus `blood build` for binaries).
- **Offline reference:** `blood guide [topic|list]`, `blood map --sig <glob>`, and `blood show --docs <sym>`.
- **Toolchains:** installed in `~/.blood/toolchains` and symlinked into `~/.local/bin/` via `./eng/update-blood.vts` (`vjs update:blood`).
