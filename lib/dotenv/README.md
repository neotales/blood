# neotales.dotenv (Blood)

Parse and edit dotenv documents in memory while preserving comments, blank
lines, quoting, and key order. A Blood port of
[`neotales-dotenv`](https://github.com/neotales/rs-dotenv). Core parsing,
quoting, escapes, CRLF/BOM handling, and edit semantics match the Rust
original; the deliberate divergences are listed under
[Semantics notes](#semantics-notes) (notably `ParseErrorKind` variants,
`Node.Variable` vs Rust's `Node::Assignment`, and span field names).
Zero dependencies, pure in-memory (no I/O, no `$NAME` interpolation, and
no key-naming policy), and written for Blood 0.0.19.

## Install

This package lives at `lib/dotenv` in the `neotales/blood` workspace:

```blood
Package { name: "neotales.dotenv" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/dotenv`.
Its entry points are used unqualified (`parse`, `Document`,
`ParseOptions`), as in the examples below.

Documents are owned values. Read methods such as `get` borrow the
document and return owned clones, so a document stays usable after a
lookup. Edit methods take the document as a `mut` receiver (Blood
passes a dot receiver with `mut` automatically). The snippets assume a
`test` block or a function that propagates failures with `?`.

## Examples

### 1. Parse and look values up

Parsing never fails and needs no effects. Lookups are
last-assignment-wins, distinct keys keep insertion order, and both
full-line and inline comments are collected without the leading `#`.
Key lookups (`get`, `get_assignment`, `contains_key`,
`occurrence_count`) are O(1): they go through a
`std.SecureMap<str, u64>` index (see [Semantics notes](#semantics-notes))
rather than scanning the node list.

```blood
let document = parse("# app\nAPP_NAME='neotales' # label\nDEBUG=true\nDEBUG=false\n")
assert document.keys() == ["APP_NAME", "DEBUG"]
assert document.get("DEBUG") == .Some("false")
assert document.get("MISSING") == .None
assert document.occurrence_count("DEBUG") == 2u64
assert document.entries() == [("APP_NAME", "neotales"), ("DEBUG", "false")]
assert document.comments() == ["app", "label"]
```

### 2. Read quoting, export, and span details from an assignment

`get_assignment` returns the effective assignment with its decoded
value, `QuoteStyle`, `exported` flag, inline comment, and source span.
Single-quoted values are literal, while double- and backtick-quoted
values decode escapes such as `\n` and `\t`. Unquoted values are
trimmed.

```blood
let document = parse("export A='x=#y' # keep\nB=\"p\\nq\"\nC=`r\\ts`\nD= spaced \n")
if document.get_assignment("A") is .Some(a) {
    assert a.exported
    assert a.value == "x=#y"
    assert a.quote == QuoteStyle.Single
    assert a.inline_comment == .Some("keep")
}
assert document.get("B") == .Some("p\nq")
assert document.get("C") == .Some("r\ts")
assert document.get("D") == .Some("spaced")
```

### 3. Build a document from scratch

`Document.new()` starts empty. The `add_*` methods below fail with
`EditError` on an invalid key or comment or an unrepresentable value,
and `add_variable` picks quoting automatically from the literal value.
`render()` returns normalized text with LF endings.

```blood
let document = Document.new()
document.add_comment("generated config")?
document.add_variable("APP_NAME", "neotales")?
document.add_newline()
document.add_exported_variable("DEBUG", "true")?
document.add_quoted_variable("MOTD", "literal # kept", QuoteStyle.Single)?
document.add_inline_comment("shown in examples")?
assert document.render() == "# generated config\nAPP_NAME=neotales\n\nexport DEBUG=true\nMOTD='literal # kept' # shown in examples"
assert document.to_exports() == "# generated config\nexport APP_NAME=neotales\n\nexport DEBUG=true\nexport MOTD='literal # kept' # shown in examples"
```

### 4. Parse under explicit limits

`parse_with_options` fails with `ParseError` when the input exceeds
`max_input_bytes` (checked before parsing) or when parsing would
produce more than `max_nodes` nodes. `ParseOptions.new()` is unbounded
and each `with_*` call returns a copy with one limit set.
`ParseError` messages never carry input text.

```blood
let bounded = ParseOptions.new().with_max_input_bytes(3u64)
let code = try { parse_with_options("APP=1\n", bounded)?; 0u64 } catch { ParseError.InputTooLarge { len, limit } => len + limit, ParseError.TooManyNodes { .. } => 0u64 }
assert code == 9u64
let node_bounded = ParseOptions.new().with_max_nodes(1u64)
let document = parse_with_options("A=1", node_bounded)?
assert document.get("A") == .Some("1")
```

### 5. Edit a parsed document in place

These edits are upserts across every occurrence of a key. `set` keeps
the existing `exported` flag and inline comment and upgrades the quote
to double only when the old style cannot represent the new value.
`add_variable` instead resets `exported` to `false` and recomputes the
quote automatically.

```blood
let document = parse("export A='x' # keep\nB=plain\n")
document.set("A", "y")?
assert document.render() == "export A='y' # keep\nB=plain\n"
document.set("B", "has # hash")?
assert document.render() == "export A='y' # keep\nB=\"has # hash\"\n"
document.add_variable("A", "z")?
assert document.render() == "A=z # keep\nB=\"has # hash\"\n"
```

### 6. Merge, remove, and retain keys

`merge(other)` borrows `other` and applies each of its distinct
entries with `set` semantics, so comments and quote styles from
`other` are not copied. `remove` deletes every occurrence of a key and
reports whether it was present. `retain_keys` calls its predicate
exactly once per distinct key. All three are infallible.

```blood
let base = parse("export A=1\nB=2\nDEBUG=true\n")
let overrides = parse("# ignored\nB=20\nC='3'\n")
base.merge(overrides)
assert base.render() == "export A=1\nB=20\nDEBUG=true\nC=3\n"
assert base.remove("DEBUG")
assert !base.remove("DEBUG")
base.retain_keys({ key => key == "A" })
assert base.keys() == ["A"]
```

### 7. Inspect diagnostics for invalid lines

Malformed lines are preserved as `Node.Invalid` diagnostics instead of
failing the parse, and they render back verbatim. Good lines around
them still parse normally.

```blood
let document = parse("OK=1\nmissing_equals\n")
assert document.get("OK") == .Some("1")
if document.first_invalid() is .Some(diag) {
    assert diag.kind == ParseErrorKind.MissingEquals
    assert diag.source == "missing_equals"
    assert diag.span.start_line == 2u64
    assert diag.summary() == "line 2:1: expected KEY=VALUE assignment in dotenv file"
}
assert document.invalids().len() == 1u64
assert document.render() == "OK=1\nmissing_equals\n"
```

## API overview

- **Parsing** — `parse(input)` and `Document.parse(input)`
  return a `Document` with no failures. `parse_with_options(input, options)`
  and `Document.parse_with_options(...)` fail with
  `ParseError` (`InputTooLarge { len, limit }` or
  `TooManyNodes { limit }`). `ParseOptions.new()` plus
  `with_max_input_bytes(limit)` / `with_max_nodes(limit)`.
  For untrusted input, prefer the OS-entropy-seeded variants
  `parse_with_random_seed(input)` /
  `parse_with_options_random_seed(input, options)` (and their
  `Document.` aliases), which `needs { std.sys.Random }` and fail with
  `std.sys.IoError` (plus `ParseError`, unreachable without limits in
  the unbounded form): the pure
  `parse`/`parse_with_options` index seed is predictable and is **not**
  HashDoS-resistant (see [Semantics notes](#semantics-notes)).
- **Lookups** (borrow the document, return owned clones) — `get(key)`,
  `get_assignment(key)`, `contains_key(key)`, `occurrence_count(key)`
  are O(1) `std.SecureMap<str, u64>` index lookups; `keys()`,
  `entries()`, `assignments()`, `assignments_for(key)`,
  `comments()`, `nodes()`, `at(index)`, `len()` / `node_count()`,
  `key_count()`, `is_empty()`, `invalids()`, `first_invalid()`.
  `Document.new_with_random_seed()` additionally builds a document
  whose index is seeded from OS entropy (`needs { std.sys.Random }`,
  `fails { std.sys.IoError }`), as does `Document.with_capacity(keys)`
  in pure form (preallocates index room for at least `keys` distinct
  keys); `Document.new()`, `parse`, and `parse_with_options` stay pure
  and effect-free. `render_into(out)` / `exports_into(out)` append the
  rendered text to a caller-owned `std.bytes.Bytes` buffer.
- **Edits** — `set`, `add_variable`, `add_exported_variable`,
  `add_quoted_variable(key, value, quote)`, `add_comment(text)`, and
  `add_inline_comment(text)` fail with `EditError` (`EmptyKey`,
  `InvalidKey`, `InvalidComment`, `UnrepresentableValue`). Infallible:
  `add_newline()`, `remove(key) -> bool`, `retain_keys(pred)`,
  `merge(other)`, and `clear()`. Rendering: `render()` and
  `to_exports()` (a single `export` prefix on every variable line).
  Output is **not** shell-escaped, so do not execute it in a shell.
- **Types** — `Assignment { key, value, quote, exported,
  inline_comment, span }`, `Node` (`Blank`, `Comment`, `Variable`,
  `Invalid`), `ParseDiagnostic { kind, source, span }` with
  `summary()`, `ParseErrorKind` with `message()` and `is_unterminated()`,
  `QuoteStyle` (`Unquoted`, `Single`, `Double`, `Raw`) with `name()` /
  `from_name()`, and `Span` with `new(...)`, `synthetic()`, and
  `is_synthetic()`.

## Semantics notes

- Handles `\n`/`\r\n`, an optional `export ` prefix, single-quoted
  (literal, multiline), double- and backtick-quoted (escapes
  `\n \r \t \b \\ \" \' \`` plus `\uXXXX`/`\UXXXXXXXX`, multiline), and
  unquoted values (trimmed, with the first `#` starting an inline
  comment).
- Spans are 1-based, columns count Unicode scalars, and `end_col` is
  exclusive. Spans of parsed nodes record original-source coordinates
  and are not recomputed after edits, while programmatically added
  nodes carry the all-zero synthetic span.
- A single leading BOM is stripped on parse. Unknown escapes are
  preserved literally, so the parser never emits `InvalidEscape`.
- Whitespace trimming is the full Unicode `White_Space` property set in
  both the parser and the editor methods, matching Rust's
  `char::is_whitespace` / `str::trim` (e.g. U+00A0, U+2000–U+200A,
  U+202F, and U+3000 around lines, keys, values, and comments are all
  trimmed; interior whitespace is preserved, and a line containing only
  such whitespace is blank). (This is `White_Space`, not the smaller
  `Pattern_White_Space` set.)
- **Divergences from `rs-dotenv`** (core semantics otherwise match):
  - `ParseErrorKind`: for `=value`, this port emits `EmptyKey` where
    Rust emits `MissingEquals`. For unterminated quotes, this port emits
    `UnterminatedSingleQuote` / `UnterminatedDoubleQuote` /
    `UnterminatedBacktickQuote` where Rust emits the unified
    `UnterminatedQuote` (retained here for parity but never emitted).
    Code ported from Rust matching only `MissingEquals` or
    `UnterminatedQuote` must also handle the `EmptyKey` and
    `Unterminated*Quote` variants (see `ParseErrorKind.is_unterminated()`).
  - `Node`: the assignment variant is `Node.Variable(Assignment)` here,
    `Node::Assignment` in Rust.
  - `Span` fields are `start_col`/`end_col` (`u64`) here,
    `start_column`/`end_column` in Rust.
  - `Document` has a manual `std.Eq` (comparing `trailing_newline` and
    the node list; the index is derived state) and redacted `std.Show`
    impls on `Document`, `Assignment`, `Node`, and `ParseDiagnostic`
    that never print values, inline comments, comment text, or invalid
    source (mirroring Rust's redacted `Debug`). Never use a derived
    `Show` on those types.
  - There is no `$NAME`/`${VAR:-default}` interpolation in either
    implementation; `$NAME` stays literal in every quoting style.
- Key lookup is backed by a `std.SecureMap<str, u64>` index: each
  distinct key maps to a slot in parallel vectors holding insertion
  order, the occurrence count, and the last assignment's node position,
  so `get`, `get_assignment`, `contains_key`, and `occurrence_count`
  are O(1) SipHash-keyed lookups (`get_cloned_str` / `contains_str`)
  while `keys()` / `entries()` keep insertion order with
  last-assignment-wins. The index is maintained incrementally on edits:
  appends note the new assignment in O(1), `set`/`add_*` upserts and
  `add_inline_comment` rewrite matching nodes in place, and `merge` is
  a single pass over both documents; only position-shifting removals
  (`remove`, `retain_keys`) and `clear` rebuild it (one O(N) pass).
  Seeding: the pure constructors (`Document.new()`, `parse`,
  `parse_with_options`) seed purely — without OS entropy — from
  `std.sync.next_unique_id()` mixed with fixed constants, keeping them
  effect-free. They **never** call `std.sync.latch_process_seed(...)`:
  latching the process seed with a hardcoded literal would permanently
  poison the runtime root's seed with a public value and block every
  later caller from latching real entropy. The price is that the pure
  seed sequence is predictable, so pure parsing of untrusted keys is
  **not** HashDoS-resistant against offline collision precomputation.
  For untrusted input use the entropy-backed entry points
  (`parse_with_random_seed`, `parse_with_options_random_seed`,
  `Document.new_with_random_seed`), whose `SecureMap` index is seeded
  from `std.sys.Random`. If your runtime root latches OS entropy at
  startup via `std.sync.latch_process_seed`, other packages' pure
  paths are unaffected by this package either way. `Document` equality
  is a manual `std.Eq` over `trailing_newline` and nodes (the
  `SecureMap` index itself has no `Eq` impl and is ignored).
- Remaining deviation from the Rust original, by design of the port:
  decoded strings are owned per node and the original source is not
  retained (no `source()`).

## Test

```sh
blood test lib/dotenv
blood check lib/dotenv
blood lint lib/dotenv
```

## License

MIT (see repository `LICENSE.md`).
