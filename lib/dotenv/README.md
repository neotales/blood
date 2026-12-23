# dotenv (Blood)

Parse and edit dotenv documents in memory while preserving comments, blank
lines, quoting, and key order. A Blood port of
[`neotales-dotenv`](https://github.com/neotales/rs-dotenv) with identical
semantics; zero dependencies, pure in-memory (no I/O, no `$NAME`
interpolation, no key-naming policy).

```blood
namespace dotenv

let document = parse("APP_NAME='neotales' # app label\nDEBUG=true\n")
assert document.keys() == ["APP_NAME", "DEBUG"]
assert document.get("DEBUG") == .Some("true")
assert document.comments() == ["app label"]
assert document.first_invalid() == .None
```

## Editing

```blood
let document = Document.new()
document.add_comment("generated config")?
document.add_variable("APP_NAME", "neotales")?
document.set("DEBUG", "false")?
document.add_inline_comment("default")?
// render() == "# generated config\nAPP_NAME=neotales\nDEBUG=false # default"
```

- `parse(input) -> Document`, `parse_with_options(input, opts) -> Document fails { ParseError }`
  with `ParseOptions { max_input_bytes, max_nodes }` (both optional).
- Lookups are last-assignment-wins: `get`, `get_assignment`, `contains_key`,
  `occurrence_count`, `keys`, `entries` (distinct `(key, value)` pairs in
  insertion order), `comments`, `nodes`, `invalids`, `first_invalid`.
- Edits are checked (`fails { EditError }`): `set`, `add_variable`,
  `add_exported_variable`, `add_quoted_variable`, `add_comment`,
  `add_inline_comment`; infallible: `add_newline`, `remove` (all
  occurrences), `retain_keys(pred)` (called once per distinct key),
  `merge(other)` (`set` semantics per entry), `clear`.
- `render()` returns normalized text; `to_exports()` prefixes every variable
  line with `export` (single prefix). Output is **not** shell-escaped.

## Semantics notes

- Handles `\n`/`\r\n`, optional `export ` prefix, single-quoted (literal,
  multiline), double- and backtick-quoted (escapes `\n \r \t \b \\ \" \' \``
  plus `\uXXXX`/`\UXXXXXXXX`, multiline), unquoted values (trimmed; the
  first `#` starts an inline comment), blank/comment lines, and invalid
  lines preserved as `Node.Invalid` diagnostics with 1-based `Span`s
  (`start_line`/`start_col`/`end_line`/`end_col`, columns in Unicode
  scalars, `end_col` exclusive).
- A single leading BOM is stripped on parse; spans of parsed nodes record
  original-source coordinates and are not recomputed after edits.
- `ParseErrorKind` emits the specific unterminated kinds
  (`UnterminatedSingleQuote`/`UnterminatedDoubleQuote`/
  `UnterminatedBacktickQuote`), `EmptyKey` for `=value`, and
  `MissingEquals`/`TrailingCharacters` as upstream. Unknown escapes are
  preserved literally (never `InvalidEscape`).
- Deviations from the Rust original, by design of the port: decoded strings
  are owned per node and the original source is not retained (no
  `source()`); parser whitespace trimming is ASCII-only (editor inputs trim
  the full Unicode `Pattern_White_Space` set); key lookup is a linear scan
  rather than a hash index.

## Develop

```sh
blood test lib/dotenv
blood check lib/dotenv
blood lint lib/dotenv
```
