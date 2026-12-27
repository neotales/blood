# neotales.ospm.lang_tools reference

Namespace `neotales.ospm.lang_tools`, package version 0.0.3. Depends on `neotales.ospm.core` and `neotales.exec`. Constant `DEFAULT_TIMEOUT_MS` = 300000.

## The seventeen tools

| `LangTool` | Program (`program` / `as_str`) | Manager kind |
| --- | --- | --- |
| `Bun` | `bun` | `ManagerKind.Bun` |
| `Cabal` | `cabal` | `ManagerKind.Cabal` |
| `Cargo` | `cargo` | `ManagerKind.Cargo` |
| `Composer` | `composer` | `ManagerKind.Composer` |
| `Deno` | `deno` | `ManagerKind.Deno` |
| `Dotnet` | `dotnet` | `ManagerKind.Dotnet` |
| `Gem` | `gem` | `ManagerKind.Gem` |
| `Go` | `go` | `ManagerKind.Go` |
| `Jbang` | `jbang` | `ManagerKind.Jbang` |
| `Luarocks` | `luarocks` | `ManagerKind.Luarocks` |
| `Mint` | `mint` | `ManagerKind.Mint` |
| `Mix` | `mix` | `ManagerKind.Mix` |
| `Npm` | `npm` | `ManagerKind.Npm` |
| `Pipx` | `pipx` | `ManagerKind.Pipx` |
| `Pnpm` | `pnpm` | `ManagerKind.Pnpm` |
| `Rv` | `rv` | `ManagerKind.Rv` |
| `Uv` | `uv` | `ManagerKind.Uv` |

`LangTool.all()` returns all seventeen. `manager_kind` and `from_manager_kind` convert to and from `neotales.ospm.core.ManagerKind`; `from_manager_kind` returns `.None` for kinds that are not language tools.

## Operations

| Operation | Running form (needs `Process`) | Command form |
| --- | --- | --- |
| Install | `install(tool, pkg, opts)` | `install_command(tool, pkg, opts)` |
| Remove | `remove(tool, name, opts)` | `remove_command(tool, name, opts)` |
| List | `list(tool)`, `list_with_timeout(tool, timeout_ms)` | `list_command(tool)`, `list_command_with_timeout(tool, timeout_ms)` |
| Installed check | `is_installed(tool, name) -> bool` | (none) |
| Availability | `is_available(tool) -> bool` (needs `Env`, `Fs`) | (none) |
| Parsing | `parse_list_output(tool, text)`, `parse_list_bytes(tool, bytes)` | (none) |

Deno also has the static helpers `deno_install(specifier, opts)` and `deno_install_command(specifier, opts)` for raw `jsr:` / `npm:` specifiers.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Install, remove, and list for all seventeen tools | Search: no `search` operation exists in this package |
| `is_installed` for a single validated name | Update-all: no `update` operation; the facade reports `UpdateBehavior.Unsupported` |
| Raw Deno specifiers via `deno_install` / `deno_install_command` | Raw specifier installs for other tools: use a validated `PackageRef` |
| Parsing captured list output (`parse_list_output`, `parse_list_bytes`) | Parsing other tools' output formats not owned by a listed tool |
