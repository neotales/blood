# neotales.ospm.lang_tools

Builds and runs package-management commands for seventeen language toolchains using structured argv.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/lang_tools --name neotales.ospm.lang_tools
```

## What you can do 🛠️

**Build an install command.** The builder returns argv; this package does not start a shell.

```blood
let tool = neotales.ospm.lang_tools.LangTool.Cargo
let command = tool.install_command(
    neotales.ospm.core.PackageRef.from_strs("serde", .None)?,
    neotales.ospm.core.InstallOptions.new())?
```

**List installed packages.** A zero timeout selects the package's 300-second default, not an unbounded wait.

```blood
let command = neotales.ospm.lang_tools.LangTool.Cargo.list_command()?
```

## Licence

[MIT](../../../LICENSE.md)
