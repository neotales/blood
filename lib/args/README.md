# neotales.args (Blood)

Split, display, parse, and build command-line arguments with zero
dependencies. A Blood port of
[`neotales-args`](https://github.com/neotales/rs-args) with matching
semantics, with one deliberate divergence: `keep_double_dash` defaults to
`true` here (the `--` tail is stored separately in `extra()`/`trailing()`),
whereas `rs-args` defaults to merging it into `positional()`; call
`keep_double_dash(false)` for the `rs-args` behaviour. Pure in-memory
(no I/O, no shell expansion or execution).

## Install

This package lives at `lib/args` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/args
```

Examples below are from a consuming package, so names carry the
`neotales.args.` prefix (as in `lib/exec`, which depends on this package).

## Examples

**Split a command line, strictly.** `split` tolerates an unterminated
quote; `try_split` fails with the opening quote's byte `offset`.

```blood
pub fn tokenize(line: str) -> Vec<str> fails { neotales.args.SplitError } {
    neotales.args.try_split(line)?
}
// tokenize("git commit -m \"Initial commit\" \"\"")?
//   == ["git", "commit", "-m", "Initial commit", ""]

pub fn unterminated_offset(line: str) -> u64 {
    try { neotales.args.try_split(line)?; 999u64 } catch { neotales.args.SplitError { offset } => offset }
}
// unterminated_offset("é 'open") == 3u64
```

**Join for display only.** The output is quoting for humans, never a
shell command line, and it is not the inverse of `split`.

```blood
let unix = neotales.args.unix_join(["echo", "", "$$HOME", "two words"])
// unix == "echo \"\" \"\\$$HOME\" \"two words\""
// (the $$HOME above is one runtime $; $$ is Blood's escape for a literal $)

let windows = neotales.args.windows_join(["C:\\Program Files\\app", "plain"])
// windows == "\"C:\\Program Files\\app\" plain"
```

**Edit an argument vector in place, or rebuild it by value.**
`push`/`append`/`prepend`/`insert`/`remove` mutate in place (no copying of
the surviving arguments); the `*ed` forms and `without` consume and return
the vector. `from_vec` consumes its `Vec<str>` without copying it, while
`from_items` copies a borrowed slice. Builder methods on `ParseOptions`,
`SplatOptions`, and `SplatObject` likewise consume (`move`) and return the
value: chain them, or reassign (`opts = opts.boolean([...])`) — a bare
statement call discards the updated value.

```blood
pub fn editable() -> neotales.args.Args {
    let argv = neotales.args.Args.new()
    argv.push("tool")
    argv.append("--flag")
    argv.prepend("env")
    assert argv.insert(1u64, "run")
    assert argv.pop() == .Some("--flag")
    argv
}
// editable().as_slice() == ["env", "run", "tool"]

pub fn rebased() -> neotales.args.Args {
    let argv = neotales.args.Args.from_items(["status", "--short", ""])
    assert argv.remove(2u64) == .Some("")
    argv.prepended("--no-pager")
}
// rebased().to_unix_string() == "--no-pager status --short"
```

**Hand raw OS `argv` bytes to a child process.** `to_bytes_vec()`
(and the consuming `into_bytes_vec()`) turns each argument into an
owned `std.bytes.Bytes` buffer with every byte preserved verbatim —
including UTF-8, empty strings, and embedded NUL/control bytes —
ready to pass straight to `std.sys.RawCommand.new(...)`. This is
Blood's counterpart to Rust's `Args::into_os_strings` and to
`neotales-args`'s `into_os_strings` in Rust; unlike the display-only
`to_unix_string`/`to_windows_string` forms, nothing is quoted,
escaped, or rewritten.

```blood
pub fn raw_git_argv() -> Vec<std.bytes.Bytes> {
    neotales.args.Args.from_items(["git", "status", ""]).to_bytes_vec()
}
// raw_git_argv().len() == 3u64
// raw_git_argv()[2].is_empty()   (the empty argument stays empty)
// std.sys.RawCommand.new(raw_git_argv())  // raw OS argv handoff

let owned = neotales.args.Args.from_items(["café"]).into_bytes_vec()
// owned[0].view_of() == std.bytes.of_str("café")
```

**Parse with a declared option shape.** Booleans never consume the next
token, string/number options do (even a dash-leading one), aliases store
one canonical entry, and defaults fill in absent options.

```blood
pub fn parse_deploy(argv: [str]) -> neotales.args.ParsedArgs {
    let opts = neotales.args.ParseOptions.new()
        .boolean(["verbose"])
        .alias("verbose", ["v"])
        .string(["id"])
        .number(["count"])
        .default_value("color", neotales.args.ArgValue.Str("auto"))
    neotales.args.parse_with(argv, opts)
}

let parsed = parse_deploy(["-v", "--id", "001", "--count", "-7", "input.txt", "--", "--later"])
// parsed.positional() == ["input.txt"]
// parsed.extra() == ["--later"]
// parsed.get_bool("verbose") == .Some(true)
// parsed.get_str("id") == .Some("001")        (string options keep leading zeros)
// parsed.get_i64("count") == .Some(-7i64)
// parsed.get_str("color") == .Some("auto")    (the default)
```

**Parse with inference when you declare nothing.** `--no-name` negates,
repeats collect into `ArgValue.Array`, `-abc` groups short flags, and
`stop_early(true)` turns the rest of the line into positionals.

```blood
let parsed = neotales.args.parse(["--watch", "--no-color", "--tag", "a", "--tag", "b", "-abc"])
assert parsed.get_bool("watch") == .Some(true)
assert parsed.get_bool("color") == .Some(false)
assert parsed.get_bool("a") == .Some(true)
match parsed.get_array("tag") {
    .Some(values) => assert values == [neotales.args.ArgValue.Str("a"), neotales.args.ArgValue.Str("b")],
    .None => assert false,
}

let stopped = neotales.args.parse_with(["--verbose", "file.txt", "--trace"],
    neotales.args.ParseOptions.new().boolean(["verbose"]).stop_early(true))
// stopped.positional() == ["file.txt", "--trace"]
```

**Build tokens with `splat`, and round-trip them.** Names are dasherized
by default, single-character keys use short flags, and with no `assign`
token a dash-leading value is glued on as `--name=value` so it cannot be
re-read as a flag downstream.

```blood
pub fn build_clone() -> Vec<str> {
    let object = neotales.args.SplatObject.new()
        .command(["git", "clone"])
        .positional(["src", "dest"])
        .option_i64("depth", 1i64)
        .flag("verbose", false)
        .option_str("internalNote", "omitted")
    let opts = neotales.args.SplatOptions.new().assign("=").excludes([neotales.args.KeyPattern.prefix("internal")])
    neotales.args.splat_with(object, opts)
}
// build_clone() == ["git", "clone", "src", "dest", "--depth=1", "--no-verbose"]

let tokens = neotales.args.splat(neotales.args.SplatObject.new().option_str("user", "--admin").option_i64("count", -7i64))
// tokens == ["--user=--admin", "--count=-7"]
let round_trip = neotales.args.parse_with(tokens, neotales.args.ParseOptions.new().string(["user"]).number(["count"]))
// round_trip.get_str("user") == .Some("--admin")
// round_trip.get_bool("admin") == .None
// round_trip.get_i64("count") == .Some(-7i64)
```

## API overview

### Splitting and joining

- `split(input: str) -> Vec<str>`: ASCII space separates unquoted
  arguments; quotes group only at the start of an argument; `""`/`''`
  preserve empty arguments; tabs and newlines stay literal;
  backslash-space outside quotes is kept with its backslash;
  `\`+LF (or backtick) continuations after a space are discarded.
  Unterminated quotes are tolerated.
- `try_split(input: str) -> Vec<str> fails { SplitError }`: the same
  grammar, but fails with `SplitError { kind: .UnterminatedQuote, offset }`
  where `offset` is the byte offset of the opening quote;
  `SplitError.message()` renders e.g. `unterminated quote at byte 6`.
- `unix_join(arguments: [str]) -> str`, `windows_join`, `join`:
  display-only quoting (never feed the output to a shell).

### `Args`

Owned `Vec<str>` wrapper: `new`, `from_items` (copies a slice),
`from_vec` (consumes a `Vec<str>`); in place —
`push`, `append`, `prepend`, `insert` (→ `bool`), `remove`/`pop`
(→ `Option<str>`), `extend`, `reserve`, `clear`; by value — `appended`,
`prepended`, `without`, `into_vec`; reads — `get`, `len`, `is_empty`,
`to_vec` (and `as_slice`/`items`, its Rust-parity aliases — all three
allocate owned copies; none borrows), `to_unix_string`,
`to_windows_string`;
raw byte conversion — `to_bytes_vec`/`into_bytes_vec`
(→ `Vec<std.bytes.Bytes>`, each argument's bytes verbatim,
for `std.sys.RawCommand.new(...)` raw OS `argv` handoff).

### Parsing

- `parse(arguments: [str]) -> ParsedArgs`,
  `parse_with(arguments: [str], opts: ParseOptions) -> ParsedArgs`, and
  the strict `try_parse` / `try_parse_with(...) -> ParsedArgs fails
  { ParseError }` forms. `ParseOptions.unknown(false)` makes the strict
  forms fail with `ParseError { kind: .UnknownOption, name }` (see
  `ParseError.message()`) at the first option not declared anywhere —
  directly, via `boolean_all`, or through an alias group — while
  `parse_with` drops such options instead of storing them.
  Inference recognises `true`/`false`, exact `i64`/`u64` integers
  (through `i64::MIN`/`u64::MAX`, plus radix literals) and finite
  floats; out-of-range integers stay strings. Repeated values collect
  into `ArgValue.Array`; `-abc` groups short flags; `--name=value` and
  `--no-name` negation work as shown above.
- `ParseOptions` (fluent builders consume and return the options):
  `boolean`/`string`/`number` (plus `add_boolean`/`add_string`/`add_number`;
  `number` values are trimmed of Unicode whitespace before coercion, and
  keep their original text on failure), `boolean_all`,
  `collect` (always array-collect these names), `alias(canonical,
  aliases)` (transitive groups; values are stored once under the
  canonical name and every spelling resolves in `get`),
  `default_val`/`default_value(name, ArgValue)`, `negatable(names)` to
  restrict `--no-` negation, `stop_early(bool)`, `keep_double_dash(bool)`
  (default `true` here; `rs-args` defaults to merging the `--` tail into
  positionals), `unknown(bool)` / `allows_unknown()`.
- `ArgValue`: `Bool(bool)`, `Int(i64)`, `Uint(u64)`, `Float(f64)`,
  `Str(str)`, `Array(Vec<ArgValue>)`, with `as_bool`/`as_i64`/`as_u64`/
  `as_f64`/`as_str`/`as_array` accessors.
- `ParsedArgs`: `positional`, `extra` (after `--`; merged into
  positionals when `keep_double_dash(false)`), `trailing`, `get`,
  `values`, `into_entries` (consuming),
  `get_bool`, `get_str`, `get_i64`, `get_u64`, `get_f64`, `get_array`,
  `contains_key`, `keys`, `entries`, `len`, `is_empty`, plus
  alias-resolving `insert`/`remove`.
- String/number options consume a following dash-leading token as data
  (except `--`), so `--user --admin` stays a value; untrusted
  dash-leading positionals belong after `--`, in `extra()`.

### Building (`splat`)

- `SplatObject` builders: `command` (pre-split) / `command_line` (split
  text), `positional`, `remaining` (after `--`), `extra` (emitted behind
  `--`), `option` (plus `option_str`/`option_i64`/`option_u64`/
  `option_f64`), `flag`, `argument_names`, `with_options`; reads:
  `get_option`, `contains_option`, `remove_option`, `options`.
- `SplatValue`: `Null` (emits nothing), `Bool`, `Int`, `Uint`, `Float`,
  `Str`, `Array` (repeated per item); `to_arg_value`/`from_arg_value`
  convert to and from `ArgValue`.
- `splat(obj)`, `splat_with(obj, opts)`: names are dasherized by default
  (`dasherize(false)` or `preserve_case(true)` keeps them; the two write
  the same setting, so the last call wins and explicit `splat_with`
  options override embedded ones per field). Dasherizing uses Blood's
  simple 1:1 Unicode case mappings (std has no full mappings or
  `is_uppercase`/`is_lowercase`): `ß`-style lowercase letters without a
  simple uppercase are still recognised, titlecase letters count as
  uppercase, and `İ` emits its full `i` + combining-dot lowercase — other
  full-mapping corner cases remain a divergence from `rs-args`;
  single-character keys use short flags (`short_flags(bool)`, custom
  `short_prefix`); `false` emits a negative flag via the
  `no_flag_prefix` modifier; arrays repeat the option; `Null` emits
  nothing.
- `SplatOptions`: `prefix`, `assign`, `alias(from, to)`, `includes` /
  `excludes` with `KeyPattern` (`Exact`/`Prefix`/`Suffix`/`Contains`,
  also `KeyPattern.exact`/`prefix`/`suffix`/`contains`) matched against
  raw keys (no regex), `ignore_true`/`ignore_false`,
  `emit_boolean_values` / `boolean_value_keys` / `boolean_values`,
  `argument_names`, `append_arguments`, embedded options via
  `with_options` (explicit `splat_with` options win per field), and
  `command`/`command_line` defaults.
- Security invariant: with no `assign` token configured, a long option
  whose value starts with `-` is emitted as one `flag=value` token
  (`--user=--admin`, `--count=-7`) so the value cannot be re-interpreted
  as a flag downstream. Dash-leading positionals go in `extra`.

## Develop

```sh
blood test lib/args
blood check lib/args
blood lint lib/args
```
