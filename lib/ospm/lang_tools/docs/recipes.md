# neotales.ospm.lang_tools recipes

Namespace `neotales.ospm.lang_tools`. Running forms (`install`, `remove`, `list`, `is_installed`, `deno_install`) need `std.sys.Process` and fail with `neotales.ospm.core.OspmError`. Command builders need no capabilities. `is_available` needs `std.sys.Env` and `std.sys.Fs`.

## Install with Cargo

```blood
pub fn install_serde() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("serde", .None)?
    neotales.ospm.lang_tools.LangTool.Cargo.install(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Build the install command without running it

```blood
pub fn serde_command() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("serde", .None)?
    neotales.ospm.lang_tools.LangTool.Cargo.install_command(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

## Install a global tool with the global option

```blood
pub fn install_npm_tool() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("typescript", .Some("5.4"))?
    let opts = neotales.ospm.core.InstallOptions { global: true }
    neotales.ospm.lang_tools.LangTool.Npm.install(pkg, opts)?
}
```

Each backend maps `InstallOptions` (elevation, non-interactive, force, global, timeout) onto its own CLI flags; the field meanings are defined in `neotales.ospm.core`.

## List installed packages, with an explicit timeout

```blood
pub fn list_cargo(timeout_ms: u64) -> Vec<neotales.ospm.core.InstalledPackage> needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.lang_tools.LangTool.Cargo.list_with_timeout(timeout_ms)?
}

pub fn list_cargo_command() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    neotales.ospm.lang_tools.LangTool.Cargo.list_command_with_timeout(60000u64)?
}
```

`list_command(tool)` uses the default. Passing `0` as the timeout selects `DEFAULT_TIMEOUT_MS` (300000).

## Check whether one package is installed

```blood
pub fn has_serde() -> bool needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("serde")?
    neotales.ospm.lang_tools.LangTool.Cargo.is_installed(name)?
}
```

## Remove a package

```blood
pub fn remove_serde() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    let name = neotales.ospm.core.PackageName.new("serde")?
    neotales.ospm.lang_tools.LangTool.Cargo.remove(name, neotales.ospm.core.RemoveOptions.new())?
}
```

## Install a raw Deno specifier

```blood
pub fn install_deno_specifier() -> () needs { std.sys.Process } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.lang_tools.LangTool.deno_install("npm:some-tool@1.0", neotales.ospm.core.InstallOptions.new())?
}

pub fn deno_command() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    neotales.ospm.lang_tools.LangTool.deno_install_command("jsr:@scope/tool", neotales.ospm.core.InstallOptions.new())?
}
```

These two are static helpers on `LangTool` (not methods on the `Deno` value): they take the raw specifier string because `jsr:` and `npm:` specifiers are not plain package names. The specifier parts are validated before any command is built.

## Probe availability and map kinds

```blood
pub fn cargo_ready() -> bool needs { std.sys.Env, std.sys.Fs } {
    neotales.ospm.lang_tools.LangTool.Cargo.is_available()
}

assert neotales.ospm.lang_tools.LangTool.Cargo.program() == "cargo"
assert neotales.ospm.lang_tools.LangTool.Cargo.as_str() == "cargo"
assert neotales.ospm.lang_tools.LangTool.from_manager_kind(neotales.ospm.core.ManagerKind.Cargo) == .Some(neotales.ospm.lang_tools.LangTool.Cargo)
assert neotales.ospm.lang_tools.LangTool.manager_kind(neotales.ospm.lang_tools.LangTool.Cargo) == neotales.ospm.core.ManagerKind.Cargo
```

## Parse list output you captured yourself

```blood
let parsed = neotales.ospm.lang_tools.LangTool.Cargo.parse_list_output("some text")?
let parsed_bytes = neotales.ospm.lang_tools.LangTool.Cargo.parse_list_bytes([104u8, 105u8])?
assert parsed.len() == parsed_bytes.len()
```

Both parse forms fail with `OspmError.ParseError` on output they cannot read. Each tool has its own list format; these functions know all seventeen.
