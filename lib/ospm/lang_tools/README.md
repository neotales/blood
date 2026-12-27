# neotales.ospm.lang_tools

Builds and runs package-management commands for seventeen language toolchains using structured argv, never a shell.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/lang_tools --name neotales.ospm.lang_tools
```

Depends on `neotales.ospm.core` for `PackageRef`, `PackageName`, options, and `OspmError`, and on `neotales.exec` for command construction. The seventeen tools are `Bun`, `Cabal`, `Cargo`, `Composer`, `Deno`, `Dotnet`, `Gem`, `Go`, `Jbang`, `Luarocks`, `Mint`, `Mix`, `Npm`, `Pipx`, `Pnpm`, `Rv`, and `Uv`.

## What you can do

**Install a tool package.** 🛠️ `install_command` builds the argv for the selected tool; `install` runs it. Version specs go through the tool's own syntax (for example `go install <module>@<version>`). ✨

```blood
pub fn install_serde() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("serde", .None)?
    neotales.ospm.lang_tools.LangTool.Cargo.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

**List what a tool has installed.** `list` parses each tool's own list output into the shared `InstalledPackage` type. A `timeout_ms` of 0 selects the package default (`DEFAULT_TIMEOUT_MS`, 300000), not an unbounded wait.

```blood
pub fn cargo_packages() -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.lang_tools.LangTool.Cargo.list()?
}
```

**Remove and check presence.** `remove` takes a validated `PackageName`; `is_installed` answers the same question for one name. 📦

```blood
pub fn remove_serde() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("serde")?
    neotales.ospm.lang_tools.LangTool.Cargo.remove(name, neotales.ospm.core.RemoveOptions.new())?
}
```

**Install a raw Deno specifier.** `deno_install` accepts specifiers such as `jsr:` and `npm:` that are not plain package names, and validates their parts first.

```blood
pub fn install_deno_tool() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.lang_tools.LangTool.deno_install("jsr:@scope/tool", neotales.ospm.core.InstallOptions.new())?
}
```

See the [recipes](docs/recipes.md) for install, remove, list, and parse patterns, and the [reference](docs/reference.md) for all seventeen tools and their programs.

## Licence

[MIT](../../../LICENSE.md)
