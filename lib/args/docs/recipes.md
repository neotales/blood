# neotales.args recipes

## Quoting: pick the shell, prefer the `try_` form for untrusted input

| Function family | Output | Safe for untrusted input? |
| --- | --- | --- |
| `posix_quote`, `posix_join` | POSIX shell line; words round-trip through a POSIX shell | Use `try_posix_quote` / `try_posix_join` (reject NUL) |
| `powershell_quote`, `powershell_join` | PowerShell line; apostrophes double, YAML style | Use `try_powershell_quote` / `try_powershell_join` |
| `cmd_quote`, `cmd_join` | `cmd.exe` line | No, use `try_cmd_quote` / `try_cmd_join` (reject NUL, CR/LF, `"`, `%`, `!`) |
| `join`, `unix_join`, `windows_join`, `sanitize_display` | Display only | Never treat as a shell command line |

```blood
assert neotales.args.posix_quote("plain") == "plain"
assert neotales.args.posix_quote("") == "''"
assert neotales.args.posix_quote("a'b") == "'a'\\''b'"
assert neotales.args.posix_quote("$(reboot)") == "'$(reboot)'"
assert neotales.args.powershell_quote("a b") == "'a b'"
assert neotales.args.powershell_quote("") == "''"
assert neotales.args.cmd_quote("a b") == "\"a b\""
assert neotales.args.try_posix_quote("a b")? == "'a b'"
```

`QuoteError` carries `kind` (`ContainsNul`, `ContainsNewline`, `UnsupportedChar`), `arg_index`, and `offset`; `QuoteError.message` renders it. The infallible `cmd_quote` caret-escapes dangerous characters to avoid executing injected commands, but it prioritizes not executing over exact argv round-tripping, so untrusted input must use `try_cmd_*`. `sanitize_display` is only for terminal and log lines: it escapes newlines and replaces controls, ANSI introducers, and bidi overrides with `?`.

## Split a command line

```blood
assert neotales.args.split("deno run --allow-read mod.ts") == ["deno", "run", "--allow-read", "mod.ts"]
assert neotales.args.split("echo \"\" 'hello world'") == ["echo", "", "hello world"]
assert neotales.args.try_split("a 'b c'")? == ["a", "b c"]
```

`split` is infallible and tolerant (an unterminated quote runs to end of input). `try_split` fails with `SplitError` (kind `UnterminatedQuote`, with `offset`) so callers can reject malformed input. Backslash-newline and backtick-newline join lines. A lone backslash not before a quote or newline stays literal, which keeps Windows paths like `C:\Users\test` intact.

## Parse argv

```blood
let opts = neotales.args.ParseOptions.new()
    .boolean(["verbose"])
    .string(["id"])
    .number(["count"])
    .alias("verbose", ["v"])
    .default_val("count", .Int(1i64))
let parsed = neotales.args.parse_with(["-v", "--id=001", "--count", "2", "input.txt"], opts)
assert parsed.get_flag("verbose")
assert parsed.get_i64("count") == .Some(2i64)
assert parsed.positional() == ["input.txt"]
```

Builders also include `add_boolean`, `add_string`, `add_number`, `add_collect`, `add_alias` (in-place-style spellings), `boolean_all()`, `collect(names)` (repeated values accumulate into an array), `negatable(names)` (`--no-color` style), `stop_early(true)` (everything after the first positional is positional), `keep_double_dash(false)` (merge the `--` tail into `extra`), `unknown(bool)`, and `default_value(name, value)`.

Read results with `get`, `get_str`, `get_bool`, `get_i64`, `get_u64`, `get_f64`, `get_array`, `get_strings`, `get_flag`, `contains_key`, `keys`, `entries`, `values`, `positional`, `extra`, and `trailing`. `get_flag` answers `false` for a missing flag. Typed getters return `.None` on kind mismatch instead of guessing.

Strict mode: `try_parse_with(args, opts)` fails with `ParseError` when `unknown(false)` rejects an undeclared option; plain `parse_with` drops unknowns. `parse` and `try_parse` are the no-options forms.

## Build argv with `splat` and round-trip it

```blood
let obj = neotales.args.SplatObject.new()
    .command(["git", "status"])
    .option_str("user", "--admin")
    .option_i64("count", -7i64)
    .flag("verbose", true)
assert neotales.args.splat(obj) == ["git", "status", "--user=--admin", "--count=-7", "--verbose"]
```

`SplatObject` builders: `command(values)`, `command_line(text)`, `positional(values)`, `remaining(values)`, `extra(values)`, `argument_names(names)`, `option(name, SplatValue)`, `option_str`, `option_i64`, `option_u64`, `option_f64`, `flag(name, bool)`, `with_options(opts)`, plus accessors `option`, `get_option`, `options`, `contains_option`, `remove_option`.

`SplatOptions` controls rendering: `assign("=")`, `prefix`, `short_prefix`, `short_flags`, `dasherize`, `preserve_case`, `ignore_true`, `ignore_false`, `boolean_value_keys`, `boolean_values(true, false)`, `emit_boolean_values`, `alias(from, to)`, `includes` and `excludes` with `KeyPattern` (`.Exact`, `.Prefix`, `.Suffix`, `.Contains`), and `append_arguments`.

Array values repeat the option (`--tag a --tag b`), and `Null` elements are skipped. Dash-leading string values join with `=` (`--user=--admin`) so `parse_with(splat(obj), ...)` round-trips.

## Edit an `Args` vector

```blood
let argv = neotales.args.Args.from_items(["git", "status"])
assert argv.to_unix_string() == "git status"
assert argv.prepended("--no-pager").to_unix_string() == "--no-pager git status"
let cmd = neotales.args.Args.new().option("repo", "/tmp/x").flag_if(true, "--bare")
assert cmd.len() == 2u64
```

`Args` supports `new`, `from_items`, `from_vec`, `push`, `append`, `appended`, `prepend`, `prepended`, `extend`, `insert`, `remove`, `without`, `pop`, `clear`, `get`, `is_empty`, `len`, `items`, `to_vec`, `into_vec`, `as_slice`, `as_view`, `to_bytes_vec`, `into_bytes_vec`, `reserve`, `flag_if`, `flag_opt`, `option`, `option_opt`, `push_if`, and `push_opt`. Display joins: `to_unix_string`, `to_windows_string` (display only, not shell-safe; quote first for a real command line).

## Capability table

| Capability | Supported |
| --- | --- |
| `split` / `try_split`, `posix_*`, `powershell_*`, `cmd_*` quoting and joins | Yes |
| `Args` / `ParsedArgs` / `ParseOptions` parsing and `splat` building | Yes |
| Shell evaluation or glob expansion | No, this package only manipulates argv text |
| Display joins (`join`, `unix_join`, `windows_join`) as executable lines | No, display only; use quoted joins |
