# neotales.ospm.windows

Builds Windows package-manager commands and local installer plans.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/windows --name neotales.ospm.windows
```

## What you can do

**Build a winget install command.** Commands use structured arguments rather than a shell. ✨

```blood
let command = neotales.ospm.windows.Winget.search_command("Example.App")?
assert command.program() == "winget"
```

Package-manager executables must be installed on the Windows host.

## Licence

[MIT](../../../LICENSE.md)
