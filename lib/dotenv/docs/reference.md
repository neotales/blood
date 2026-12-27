# neotales.dotenv reference

Namespace: `neotales.dotenv`. No dependencies. No file I/O, no interpolation.

## Document

Constructors: `Document.new()`, `Document.with_capacity(keys)`, `Document.new_with_random_seed()` (needs `std.sys.Random`, fails with `std.sys.IoError`), `Document.parse(input)`, `Document.parse_with_options(input, options) fails { ParseError }`, `Document.parse_with_random_seed(input)`, `Document.parse_with_options_random_seed(input, options)`.

Free functions mirror the parse forms: `parse`, `parse_with_options`, `parse_with_random_seed`, `parse_with_options_random_seed`.

Lookup: `get(key)`, `get_assignment(key)`, `assignments()`, `assignments_for(key)`, `entries()`, `keys()`, `contains_key(key)`, `occurrence_count(key)`, `key_count()`, `comments()`.

Structure: `nodes()`, `node_count()`, `at(index)`, `len()`, `is_empty()`, `invalids()`, `first_invalid()`.

Editing: `set(key, value) fails { EditError }`, `remove(key) -> bool`, `clear()`, `merge(other)`, `retain_keys(keep)`, `add_variable`, `add_exported_variable`, `add_quoted_variable(key, value, quote)`, `add_comment(text)`, `add_inline_comment(text)`, `add_newline()`.

Rendering: `render() -> str`, `render_into(mut out)`, `to_exports() -> str`, `exports_into(mut out)`.

## Types

- `Assignment`: `key`, `value`, `quote`, `exported`, `inline_comment: Option<str>`, `span`.
- `Node`: document node; `Node.span(n)`.
- `QuoteStyle`: `.Unquoted`, `.Single`, `.Double`, `.Raw`; `QuoteStyle.name(q)`, `QuoteStyle.from_name(name) -> Option<QuoteStyle>`.
- `Span`: `Span.new(start_line, start_col, end_line, end_col)`, `Span.synthetic()`, `is_synthetic(span)`.
- `ParseDiagnostic`: `summary(d)`.
- `ParseOptions`: `new()`, `with_max_input_bytes(n)`, `with_max_nodes(n)`.
- `ParseError`: `.InputTooLarge { len: u64, limit: u64 }` and `.TooManyNodes { limit: u64 }`; `ParseError.message(e)`. `ParseErrorKind` covers missing separator, empty key, unterminated single, double, and backtick quotes, trailing characters, and retained parity kinds; `ParseErrorKind.message(k)`, `ParseErrorKind.is_unterminated(k)`.
- `EditError`: `EditError.message(e)`.

## Semantics

Duplicate keys: `get` returns the last occurrence; `entries` and `keys` are de-duplicated in first-seen key order. Single-quoted values are literal. Double-quoted and backtick values process backslash escapes. Unquoted values are trimmed and an inline ` #` comment is split off. Showing a document or assignment redacts values; do not log raw parsed files if they may contain secrets.

## Not supported

- Variable interpolation (`$NAME`, `${NAME}`), command substitution, or multiline continuation beyond parser rules. The `neotales.os.env` expander handles template expansion against an explicit environment.
- File discovery (`.env` loading) or process-environment mutation.
