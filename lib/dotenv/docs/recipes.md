# neotales.dotenv recipes

## Parse, inspect, and render without losing structure

```blood
let document = neotales.dotenv.parse("# app\nAPP_NAME='neotales' # label\nDEBUG=true\nDEBUG=false\n")
assert document.keys() == ["APP_NAME", "DEBUG"]
assert document.entries() == [("APP_NAME", "neotales"), ("DEBUG", "false")]
assert document.first_invalid() == .None
assert document.render().contains("APP_NAME='neotales'")
```

`Document` keeps nodes for comments, blank lines, and assignments, so `render()` reproduces the document shape. Use `nodes()`, `node_count()`, `at(index)`, `len()`, `is_empty()`, `key_count()`, and `contains_key(key)` to inspect structure. `invalids()` and `first_invalid()` surface parse diagnostics collected during a lenient `parse`.

## Read quoting styles correctly

```blood
let document = neotales.dotenv.parse("A='x=#y'\nB=\"p\\nq\"\nC=`r\\ts`\nD= spaced \n")
assert document.get("A") == .Some("x=#y")
assert document.get("B") == .Some("p\nq")
assert document.get("C") == .Some("r\ts")
assert document.get("D") == .Some("spaced")
```

Styles (`QuoteStyle`): `.Unquoted`, `.Single` (literal, no escapes), `.Double` (backslash escapes processed), `.Raw` (backtick, escape behaviour like double). `QuoteStyle.name(q)` gives `"unquoted"`, `"single"`, `"double"`, or `"backtick"`; `QuoteStyle.from_name(name)` parses those names.

`Assignment` fields: `key`, `value` (decoded), `quote`, `exported`, `inline_comment`, `span`. Showing an `Assignment` never prints the value or comment.

## Edit a parsed document

```blood
let document = neotales.dotenv.parse("A=1\n")
document.set("A", "2")?
document.set("B", "3")?
assert document.remove("B")
assert document.render() == "A=2"
```

`set` updates an existing key or appends a new one. `remove(key) -> bool` reports whether anything was removed. `merge(other)` folds in another document, `retain_keys(keep)` drops keys the predicate rejects, and `clear()` empties the document. Appending builders: `add_variable`, `add_exported_variable`, `add_quoted_variable(key, value, quote)`, `add_comment`, `add_inline_comment`, `add_newline`. All `add_*` and `set` forms fail with `EditError` on invalid input.

`to_exports()` renders every assignment with an `export ` prefix. `exports_into(mut out)` and `render_into(mut out)` write into a `std.bytes.Bytes` buffer.

## Parse strictly with limits

```blood
let bounded = neotales.dotenv.ParseOptions.new().with_max_input_bytes(3u64)
let code = try { neotales.dotenv.parse_with_options("APP=1\n", bounded)?; 0u64 } catch { neotales.dotenv.ParseError.InputTooLarge { len, limit } => len + limit, neotales.dotenv.ParseError.TooManyNodes { .. } => 0u64 }
assert code > 0u64
```

`ParseOptions.with_max_nodes(n)` caps node count. `Document.parse_with_options(input, options)` and free `parse_with_options` fail with `ParseError`; plain `parse` collects diagnostics instead. Seed-sensitive entry points (`parse_with_random_seed`, `Document.new_with_random_seed`) need `std.sys.Random` and fail with `std.sys.IoError` in addition to `ParseError` where the source declares it; prefer the plain forms unless you need deterministic seeding behaviour from the source contract.

## Supported versus not yet supported

| Supported | Not supported |
| --- | --- |
| Parse, inspect, edit, and render dotenv text in memory | Reading or writing files (caller does I/O) |
| Comments, blank lines, quoting, `export`, spans, duplicate keys | `$NAME` interpolation or expansion |
| Strict parsing with byte and node limits, plus lenient diagnostics | Multiline values beyond what the parser accepts (check `invalids()` for rejected lines) |
| `render()` and `to_exports()` output | Applying values to the process environment (use `neotales.os.env` for that) |
