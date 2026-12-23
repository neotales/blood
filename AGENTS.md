# neotales/blood

This folder is the coordination root for Neotales Blood repositories. Each subfolder (other than explicitly allowlisted `docs/` and `eng/`) is an independent git checkout ignored by `.gitignore` — never add child repositories as git submodules.

## Default branch

GitHub repos in this folder use `dev` as the default branch, not `main`. Push new commits to `dev`. Do not open a `main` branch unless a published URL already depends on it.

CI runs on every branch, not only `dev`.

## Canonical standards

Public canonical standards live in [`neotales/docs`](https://github.com/neotales/docs/blob/dev/standards/README.md):
[CI/CD](https://github.com/neotales/docs/blob/dev/standards/ci-cd.md),
[Git](https://github.com/neotales/docs/blob/dev/standards/git.md),
[repository layout](https://github.com/neotales/docs/blob/dev/standards/repo-layout.md), and
[scripting](https://github.com/neotales/docs/blob/dev/standards/scripting.md).
Link to them rather than copying them; a child repo's `AGENTS.md` may add stricter local rules but must not contradict them.

## Layout and inventory

- `REPOS.md` tracks the Blood repositories managed under this workspace; update it when adding or retiring a child repo.
- Shared documentation lives under `docs/` and shared automation (VaelJS `.vts`/`.ts` scripts) lives under `eng/`.
- Child repo clones and `.blood/` store directories are ignored; do not stage them.

## Blood skill & workflow

- **Use the `blood` skill** before writing, editing, testing, or debugging Blood code in this workspace or any child repo. If it is not loaded in your agent's skill list, read upstream [`skills/blood/SKILL.md`](https://github.com/anomalyco/blood/blob/HEAD/skills/blood/SKILL.md) (and `blood guide`).
- Blood (`anomalyco/blood`) is pre-alpha with no backward compatibility before 1.0. Blood's crypto and TLS packages are unaudited and must not be used in production.
- **Inner loop:** edit `.blood` files, then run `blood test` (incremental; skips unaffected tests).
- **Finish gate:** run `blood check` and `blood lint` (plus `blood build` for binaries).
- **Offline reference:** `blood guide [topic|list]`, `blood map --sig <glob>`, and `blood show --docs <sym>`.
- **Toolchains:** installed in `~/.blood/toolchains` and symlinked into `~/.local/bin/` via `./eng/update-blood.vts` (`vjs update:blood`).
