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
- `lib/<name>/` or `lib/<group>/<name>/`: Blood library packages (each with `package.blood`, `src/`, and tests). Platform groups are `lib/os/`, `lib/linux/`, `lib/darwin/`, and `lib/win/`; everything else is top-level.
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
| `lib/crypto/` | `neotales.crypto` |
| `lib/dotenv/` | `neotales.dotenv` |
| `lib/exec/` | `neotales.exec` |
| `lib/exec_script/` | `neotales.exec_script` |
| `lib/gotmpl/` | `neotales.gotmpl` |
| `lib/run_script/` | `neotales.run_script` |
| `lib/sprig/` | `neotales.sprig` |
| `lib/ssh/` | `neotales.ssh` |
| `lib/x509/` | `neotales.x509` |
| `lib/os/elevated/` | `neotales.os` |
| `lib/os/env/` | `neotales.os.env` |
| `lib/os/keyring/` | `neotales.os.keyring` |
| `lib/os/user/` | `neotales.os.user` |
| `lib/linux/libsecret/` | `neotales.linux.libsecret` |
| `lib/darwin/keychain/` | `neotales.darwin.keychain` |
| `lib/win/acl/` | `neotales.win.acl` |
| `lib/win/cred/` | `neotales.win.cred` |

## Blood skill & workflow

- **Use the `blood` skill** before writing, editing, testing, or debugging Blood code in this repo. If it is not loaded in your agent's skill list, read upstream [`skills/blood/SKILL.md`](https://github.com/anomalyco/blood/blob/HEAD/skills/blood/SKILL.md) (and `blood guide`).
- Blood (`anomalyco/blood`) is pre-alpha with no backward compatibility before 1.0. Blood's crypto and TLS packages are unaudited and must not be used in production.
- **Inner loop:** edit `.blood` files, then run `blood test` (incremental; skips unaffected tests).
- **Finish gate:** run `blood check` and `blood lint` (plus `blood build` for binaries).
- **Offline reference:** `blood guide [topic|list]`, `blood map --sig <glob>`, and `blood show --docs <sym>`.
- **Toolchains:** installed in `~/.blood/toolchains` and symlinked into `~/.local/bin/` via `./eng/update-blood.vts` (`vjs update:blood`).
