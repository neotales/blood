# args (Blood)

Split, display, parse, and build command-line arguments with zero
dependencies. A Blood port of
[`neotales-args`](https://github.com/neotales/rs-args) with matching
semantics; pure in-memory (no I/O, no shell expansion or execution).

```blood
namespace args

assert split("git commit -m \"Initial commit\" \"\"") == ["git", "commit", "-m", "Initial commit", ""]
assert unix_join(["echo", "", "$HOME"]) == "echo \"\" \"\\$$HOME\""

let opts = ParseOptions.new()
    .boolean(["verbose"])
    .alias("verbose", ["v"])
    .string(["id"])
let parsed = parse_with(["-v", "input.txt", "--id", "001", "--count", "-7"], opts)
assert parsed.positional() == ["input.txt"]
assert parsed.get_bool("verbose") == .Some(true)
assert parsed.get_i64("count") == .Some(-7i64)

let object = SplatObject.new()
    .command(["git", "clone"])
    .positional(["src", "dest"])
    .option_i64("depth", 1i64)
    .flag("verbose", false)
assert splat_with(object, SplatOptions.new().assign("=")) == ["git", "clone", "src", "dest", "--depth=1", "--no-verbose"]
```

## Splitting and joining

- `split(input) -> Vec<str>`: ASCII space separates unquoted arguments;
  quotes group only at the start of an argument; `""`/`''` preserve empty
  arguments; tabs and newlines stay literal; backslash-space outside quotes
  is kept with its backslash; `\`+LF (or backtick) continuations after a
  space are discarded. Unterminated quotes are tolerated.
- `try_split(input) -> Vec<str> fails { SplitError }`: same grammar, but
  fails with `SplitError { kind: .UnterminatedQuote, offset }` where
  `offset` is the byte offset of the opening quote.
- `unix_join`, `windows_join`, `join`: display-only quoting (never feed the
  output to a shell; it is not the inverse of `split`).

## Parsing

- `parse(argv)`, `parse_with(argv, opts)`: typed options with inference
  (`true`/`false`, exact `i64`/`u64` integers through `i64::MIN`/`u64::MAX`,
  radix literals, finite floats; out-of-range integers stay strings),
  repeated values collected into `ArgValue.Array`, `-abc` short groups,
  `--name=value`, and `--no-name` negation.
- `ParseOptions`: `boolean`/`add_boolean`, `boolean_all`, `string`/`add_string`,
  `number`/`add_number`, `collect` (always array-collect these names),
  `alias(canonical, aliases)` (transitive groups; values are stored once
  under the canonical name and every spelling resolves in `get`),
  `default_val`/`default_value`, `negatable(names)` to restrict `--no-`
  negation, `stop_early(bool)`, and `keep_double_dash(bool)`.
- String/number options consume a following dash-leading token as data
  (except `--`), so `--user --admin` stays a value; untrusted dash-leading
  positionals belong after `--`, in `ParsedArgs.extra()`.
- `ParsedArgs`: `positional`, `extra` (after `--`; merged into positionals
  with `keep_double_dash(false)`), `get`, `get_bool`, `get_str`, `get_i64`,
  `get_u64`, `get_f64`, `get_array`, `contains_key`, `keys`, `entries`,
  `len`, `is_empty`, plus alias-resolving `insert`/`remove`.

## Building

- `Args`: owned vector with `new`, `from_vec`, `push`, `append`/`appended`,
  `prepend`/`prepended`, `insert`, `remove`, `pop`, `without`, `clear`,
  `get`, `len`, `is_empty`, `as_slice`/`items`, `to_unix_string`, and
  `to_windows_string`.
- `splat(obj)`, `splat_with(obj, opts)`: `SplatObject` builders `command`
  (pre-split) / `command_line` (split text), `positional`, `remaining`,
  `extra`, `option` (plus `option_str`/`option_i64`/`option_u64`/`option_f64`),
  and `flag`. Names are dasherized by default (`dasherize(false)` or
  `preserve_case(true)` keeps them); single-character keys use short flags
  (`short_flags(bool)`, custom `short_prefix`); `false` emits a negative
  flag via the `no_flag_prefix` modifier; arrays repeat the option; `Null`
  emits nothing.
- `SplatOptions`: `prefix`, `assign`, `alias(from, to)`, `includes` /
  `excludes` with `KeyPattern.Exact`/`Prefix`/`Suffix`/`Contains` matched
  against raw keys (no regex), `ignore_true`/`ignore_false`,
  `emit_boolean_values` / `boolean_value_keys` / `boolean_values`,
  `argument_names`, `append_arguments`, and embedded options via
  `SplatObject.with_options` (explicit `splat_with` options win per field).
- Security invariant: with no `assign` token configured, a long option
  whose value starts with `-` is emitted as one `flag=value` token
  (`--user=--admin`, `--count=-7`) so the value cannot be re-interpreted as
  a flag downstream. Dash-leading positionals go in `extra`.

## Develop

```sh
blood test lib/args
blood check lib/args
blood lint lib/args
```
