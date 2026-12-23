# neotales/blood

This repository is a Blood workspace monorepo (`workspace.blood` with `members: ["lib/*"]`).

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

- `workspace.blood`: root Blood workspace including all `lib/*` packages.
- `lib/<name>/`: Blood library packages (each with `package.blood`, `src/`, and tests).
- `docs/`: shared documentation.
- `eng/`: shared automation scripts (VaelJS `.vts`/`.ts`).
- `.blood/` store directories are ignored; never commit them.

## Package naming

Use snake_case consistently for a package identifier: the directory is
`lib/<pkg_name>/`, its manifest declares `Package { name: "<pkg_name>" }`, and
source files declare `namespace <pkg_name>;`. Use underscores where words
join; never use hyphens in these identifiers.

## Blood skill & workflow

- **Use the `blood` skill** before writing, editing, testing, or debugging Blood code in this repo. If it is not loaded in your agent's skill list, read upstream [`skills/blood/SKILL.md`](https://github.com/anomalyco/blood/blob/HEAD/skills/blood/SKILL.md) (and `blood guide`).
- Blood (`anomalyco/blood`) is pre-alpha with no backward compatibility before 1.0. Blood's crypto and TLS packages are unaudited and must not be used in production.
- **Inner loop:** edit `.blood` files, then run `blood test` (incremental; skips unaffected tests).
- **Finish gate:** run `blood check` and `blood lint` (plus `blood build` for binaries).
- **Offline reference:** `blood guide [topic|list]`, `blood map --sig <glob>`, and `blood show --docs <sym>`.
- **Toolchains:** installed in `~/.blood/toolchains` and symlinked into `~/.local/bin/` via `./eng/update-blood.vts` (`vjs update:blood`).
