# neotales/blood

Blood workspace monorepo for Neotales libraries under [`lib/`](lib/README.md).

## Repository layout

- [`workspace.blood`](workspace.blood): root Blood workspace (`members: ["lib/*"]`).
- [`lib/`](lib/README.md): Blood library packages (`lib/<name>/package.blood`).
- [`eng/`](eng/update-blood.vts): workspace automation scripts (VaelJS `.vts`/`.ts`).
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
