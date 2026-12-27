# neotales.os.env reference

All symbols are in namespace `neotales.os.env`. This package is pure Blood: no FFI, no process mutation.

## Types

| Type | Meaning |
| --- | --- |
| `Environment` | Insertion-ordered, platform-aware in-memory environment. |
| `Platform` | `.Unix` (case-sensitive keys, `:` separator) or `.Windows` (ASCII case-insensitive keys, `;` separator). `Platform.host()` picks from `std.os.target()`. |
| `EnvDiff` | Ordered sequence of checked edits (`EnvChange`). |
| `EnvChange` | `.Set { key, value }`, `.Unset { key }`, `.PathPrepend { key, value }`, `.PathAppend { key, value }`, `.PathRemove { key, value }` (the PATH variants carry the single entry in `value`). |
| `Shell` | `.Sh`, `.Bash`, `.Zsh`, `.Fish`, `.PowerShell`, `.Nushell`. |
| `ExpandOptions` | Limits and Windows percent switch for expansion. `MAX_DEPTH = 128` is the hard nesting cap; the default configured limit is 16. |
| `ProcessEnv` | Lazy copy-on-write view over `std.sys.Env`. |
| `EnvError`, `EnvErrorKind` | Checked failure. `describe()` never echoes a key, value, or message. |

## Environment

Constructors: `Environment.new(platform)`, `Environment.with_capacity(platform, capacity)`.

Methods: `get(key) -> Option<str>`, `get_key_value(key)`, `has(key)` and `contains_key(key)`, `insert(key, value) -> Option<str> fails { EnvError }`, `remove(key) -> Option<str>`, `clear()`, `len()`, `is_empty()`, `reserve(additional)`, `entries() -> Vec<(str, str)>`, `keys() -> Vec<str>`, `platform()`, `path() -> Option<str>`, `split_path() -> Vec<str>`, `has_path(entry)`, `prepend_path(entry) -> bool fails { EnvError }`, `append_path(entry) -> bool fails { EnvError }`, `remove_path(entry) -> bool fails { EnvError }`.

## Platform and PATH helpers

`Platform.host()`, `Platform.path_key()`, `Platform.path_separator()`, `Platform.text_eq(left, right)`, `Platform.split_path(raw)`, `Platform.join_path(entries)`, `Platform.append_path(raw, entry)`, `Platform.prepend_path(raw, entry)`, `Platform.remove_path(raw, entry)`, `Platform.has_path(raw, entry)`.

Free helpers with explicit platform: `split_path(raw, platform)`, `append_path_platform(raw, entry, platform)`, `prepend_path_platform(raw, entry, platform)`, `remove_path_platform(raw, entry, platform)`, `has_path_platform(raw, entry, platform)`.

## Expansion

Free functions: `expand(template, scope)`, `expand_with(template, lookup)`.

`ExpandOptions`: `new()`, `expand(template, scope)`, `expand_in(template, mut scope)`, `expand_with_command(template, scope, run_cmd)`, `expand_in_with_command(template, mut scope, run_cmd)`, and builders `with_max_depth`, `with_max_input_bytes`, `with_max_output_bytes`, `with_max_assignments`, `with_max_assignment_bytes`, `with_max_commands`, `with_max_command_args`, `with_windows_percent`, `with_windows_variables` (the `rs-env` alias spelling for the same switch).

Defaults from `ExpandOptions.new()`: depth 16, 1 MiB input and output, 1024 assignments, 1 MiB of assignment bytes, 32 commands, 1024 command arguments, Windows percent references off.

Expansion grammar: names match `[A-Za-z_][A-Za-z0-9_]*`. Values are inserted literally and never re-expanded. `$$` is a literal `$`. A backslash run before `$` follows the pairing rule documented in the source. Without a command runner, `$(...)` is literal text.

## EnvDiff

Constructors and builders: `EnvDiff.new()`, `set(key, value)`, `unset(key)`, `path_prepend(key, entry)`, `path_append(key, entry)`, `path_remove(key, entry)`, `append(other)`, `extend(other)` (method form in source is `mut diff`), `clear()`.

Inspection: `changes()`, `len()`, `is_empty()`, `affected_keys(platform)`, `EnvChange.key(change)`.

Application: `apply(base) -> Environment fails { EnvError }` (input unchanged), `apply_to(mut env)`, `reverse(base)`, static `EnvDiff.diff(before, after)`.

Rendering: `render(shell)`, `render_for(shell, platform)`. Both fail with `EnvError` and return text containing the real values, so treat the output as sensitive.

Key rules for diffs are stricter than for `Environment`: diff keys must match `[A-Za-z_][A-Za-z0-9_]*`.

## Process view and MutableEnv service

Free readers need `std.sys.Env`: `get_var(key)`, `try_get_var(key)`, `has_var(key)`, `has_path(entry)`, `vars()`, `vars_lossy()`, `process_environment_snapshot()`.

`ProcessEnv`: `new()`, `from_environment(initial)`, `is_cloned()`, `get_var(key)`, `has_var(key)`, `set_var(key, value)`, `unset_var(key) -> bool`, `has_path(entry)`, `vars()`, `snapshot()`. All except `new`, `from_environment`, and `is_cloned` need `std.sys.Env`.

`MutableEnv` service methods: `get`, `has`, `set`, `unset`, `vars`, `snapshot`. Layers: `MutableEnv.Live` (needs `std.sys.Env`, snapshots lazily) and `MutableEnv.FromEnv(move initial)` (no `std.sys.Env` needed). Free helpers `set_var(key, value)` and `unset_var(key) -> bool` need `MutableEnv` and forward to it. They are in-memory only.

## Shell

`Shell.parse(name) -> Option<Shell>`, `Shell.as_str(shell)`, `Shell.name(shell)`, free `parse_shell(name) fails { ParseShellError }`. Accepted names, ignoring ASCII case: `sh`, `bash`, `zsh`, `fish`, `powershell`, `pwsh`, `nushell`, `nu`.

## Errors

`EnvError.describe(err)`, `EnvError.kind(err)`, `EnvError.new(kind)`, `EnvErrorKind.describe(kind)`. Supporting enums: `InvalidKeyReason` (`.Empty`, `.ContainsEquals`, `.ContainsNul`, `.InvalidCharacter`), `InvalidPathEntryReason` (`.Empty`, `.ContainsSeparator`, `.ContainsNewline`), `NonUnicodeTarget` (`.Key`, `.Value`), `LimitKind`, `SyntaxReason`, and `ParseShellError`. Descriptions are redacted: they never contain a caller key, value, or message.

## Not supported in this package

- Mutating the real process environment. Use `neotales.os.env.unsafe`.
- Spawning commands for `$(...)`. Supply your own runner to `expand_with_command`.
- Reading or writing `.env` files. Use `neotales.dotenv` for file text and this package for in-memory values.
