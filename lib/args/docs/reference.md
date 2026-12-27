# neotales.args reference

Namespace: `neotales.args`. No dependencies.

## Args (argv vector)

Constructors: `Args.new()`, `Args.from_items(values)`, `Args.from_vec(values)`.

Mutators: `push(argument)`, `append(argument)`, `appended(argument)`, `prepend(argument)`, `prepended(argument)`, `extend(values)`, `insert(index, argument) -> bool`, `remove(index) -> Option<str>`, `without(index) -> Option<Args>`, `pop() -> Option<str>`, `clear()`, `reserve(spare)`, `push_if(cond, argument)`, `flag_if(cond, argument)`, `push_opt(opt)`, `flag_opt(opt)`, `option(name, value)`, `option_opt(name, opt)`.

Access: `get(index)`, `len()`, `is_empty()`, `items()`, `to_vec()`, `into_vec()`, `as_slice()`, `as_view()`, `to_bytes_vec()`, `into_bytes_vec()`, `to_unix_string()`, `to_windows_string()`.

## Splitting

`split(input) -> Vec<str>`, `try_split(input) -> Vec<str> fails { SplitError }`. `SplitError` has `kind` (`SplitErrorKind`, including `.UnterminatedQuote`), `offset`, and `message()`.

## Quoting and joining

POSIX: `posix_quote(argument)`, `posix_join(arguments)`, `try_posix_quote(argument)`, `try_posix_join(arguments)`.

PowerShell: `powershell_quote(argument)`, `powershell_join(arguments)`, `try_powershell_quote(argument)`, `try_powershell_join(arguments)`.

cmd.exe: `cmd_quote(argument)`, `cmd_join(arguments)`, `try_cmd_quote(argument)`, `try_cmd_join(arguments)`.

Display only: `join(arguments)`, `unix_join(arguments)`, `windows_join(arguments)`, `sanitize_display(text)`.

`QuoteError` fields: `kind` (`QuoteErrorKind`: `.ContainsNul`, `.ContainsNewline`, `.UnsupportedChar`), `arg_index`, `offset`; `QuoteError.message(e)`. `try_posix_*` rejects NUL. `try_powershell_*` rejects its documented unsafe set. `try_cmd_*` rejects NUL, CR/LF, `"`, `%`, and `!`. The infallible `cmd_quote` caret-escapes instead of failing; use `try_cmd_*` for untrusted input.

## Parsing

Free functions: `parse(arguments)`, `try_parse(arguments)`, `parse_with(arguments, opts)`, `try_parse_with(arguments, opts)`, all returning `ParsedArgs` (the `try_` forms fail with `ParseError`).

`ParseOptions.new()` builders: `boolean(names)`, `string(names)`, `number(names)`, `collect(names)`, `add_boolean`, `add_string`, `add_number`, `add_collect`, `alias(canonical, aliases)`, `add_alias`, `negatable(names)`, `boolean_all()`, `default_val(name, value)`, `default_value(name, value)`, `unknown(enabled)`, `stop_early(enabled)`, `keep_double_dash(enabled)`. Inspection: `allows_unknown`, `is_boolean_all`, `boolean_names`, `string_names`, `number_names`, `collect_names`, `names_boolean`, `defaults`, `stops_early`, `keeps_double_dash`.

`ParsedArgs`: `new()`, `get(name)`, `get_str`, `get_bool`, `get_i64`, `get_u64`, `get_f64`, `get_array`, `get_strings`, `get_flag(name) -> bool`, `contains_key`, `keys`, `entries`, `into_entries`, `values`, `positional()`, `extra()`, `trailing()`, `insert(name, value)`, `remove(name)`, `len()`, `is_empty()`.

`ArgValue`: `.Bool(bool)`, `.Int(i64)`, `.Uint(u64)`, `.Float(f64)`, `.Str(str)`, `.Array(Vec<ArgValue>)` (no null variant); accessors `as_str`, `as_bool`, `as_i64`, `as_u64`, `as_f64`, `as_array`. `ParseError` has `name`, `kind` (`ParseErrorKind`), and `message()`.

Aliases resolve to the canonical name. `--name=value` and `--name value` both work. `--` keeps the tail in `extra()`. `stop_early(true)` makes the first positional stop option parsing.

## Splat (object to argv)

`SplatObject.new()`, builders `command`, `command_line`, `positional`, `remaining`, `extra`, `argument_names`, `option(name, SplatValue)`, `option_str`, `option_i64`, `option_u64`, `option_f64`, `flag(name, bool)`, `with_options(opts)`; accessors `get_option`, `options`, `contains_option`, `remove_option`.

Free: `splat(obj)`, `splat_with(obj, opts)`.

`SplatOptions.new()` builders: `assign(token)`, `prefix(p)`, `short_prefix(p)`, `short_flags(enabled)` and `short_flag(enabled)`, `dasherize(enabled)`, `preserve_case(enabled)`, `ignore_true(enabled)`, `ignore_false(enabled)`, `boolean_value_keys(names)`, `add_boolean_value_keys`, `boolean_values(t, f)`, `emit_boolean_values(enabled)`, `alias(from, to)`, `argument_names(names)`, `append_arguments(enabled)`, `command`, `command_line`, `includes(patterns)`, `excludes(patterns)`, `no_flag_prefix(prefix)`. Inspection: `get_assign`, `get_prefix`, `alias_for`, `boolean_value_key_names`, `includes_patterns`, `excludes_patterns`.

`KeyPattern`: `.Exact(name)`, `.Prefix(p)`, `.Suffix(s)`, `.Contains(sub)` via constructors `KeyPattern.exact`, `prefix`, `suffix`, `contains`; `matches(pattern, name)`.

`SplatValue`: `.Null`, `.Bool(bool)`, `.Int(i64)`, `.Uint(u64)`, `.Float(f64)`, `.Str(str)`, `.Array(Vec<SplatValue>)`; conversions `from_arg_value`, `to_arg_value`, accessors `as_str`, `as_bool`, `as_i64`, `as_u64`, `as_f64`, `as_array`, `is_null`. `Command` enum in this module: `.Line(str)` (split with `split`) and `.Args(Vec<str>)` (verbatim); helpers `resolve(command)`, `as_args(command)`, `as_line(command)`.

Default rendering dasherizes camelCase keys (`myOption` -> `--my-option`) unless `preserve_case(true)`. Single-character options use a short flag (`-f`) unless `short_flags(false)`.

## Not supported

- Executing anything. Hand argv to `neotales.exec.Command.from_args` or similar.
- Shell expansion of split input (no variable or glob expansion in `split`).
- Treating display joins as executable command lines.
