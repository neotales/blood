# neotales/blood

Workspace root, shared standards, and cross-repository tracking for Neotales Blood (`neotales/blood-*`) repositories.

## Repository layout

Subfolders inside this directory are separate, independent git clones (never git submodules) and are ignored by default in [`.gitignore`](.gitignore). Only shared root files, `docs/`, and `eng/` are tracked here.

## Documentation and standards

- [Repository conventions and workflow (`AGENTS.md`)](AGENTS.md)
- [Repository inventory (`REPOS.md`)](REPOS.md)
- [License (`LICENSE.md`)](LICENSE.md)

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

Inner loop inside a child Blood repository:

```sh
blood test
blood check && blood lint
```
