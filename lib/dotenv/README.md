# neotales.dotenv

Parse and edit dotenv documents in memory while preserving comments, blank lines, quoting, and key order.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/dotenv --name neotales.dotenv
```

This package does no file I/O and no `$NAME` interpolation. Callers read and write the files themselves.

## What you can do

**Parse a document and look values up.** 📄 Duplicate keys keep the last value from `get()`. `occurrence_count()` reports how many times a key appears.

```blood
let document = neotales.dotenv.parse("# app\nAPP_NAME='neotales' # label\nDEBUG=true\nDEBUG=false\n")
assert document.keys() == ["APP_NAME", "DEBUG"]
assert document.get("DEBUG") == .Some("false")
assert document.get("MISSING") == .None
assert document.occurrence_count("DEBUG") == 2u64
assert document.entries() == [("APP_NAME", "neotales"), ("DEBUG", "false")]
assert document.comments() == ["app", "label"]
```

**Read quoting, export, and span details.** 🔎 `get_assignment` returns the parsed node for one key.

```blood
let document = neotales.dotenv.parse("export A='x=#y' # keep\nB=\"p\\nq\"\nC=`r\\ts`\nD= spaced \n")
if document.get_assignment("A") is .Some(a) {
    assert a.exported
    assert a.value == "x=#y"
    assert a.quote == neotales.dotenv.QuoteStyle.Single
    assert a.inline_comment == .Some("keep")
}
assert document.get("B") == .Some("p\nq")
assert document.get("C") == .Some("r\ts")
assert document.get("D") == .Some("spaced")
```

**Build a document from scratch.** 🏗️ `render()` writes plain assignments and `to_exports()` prefixes every variable with `export`.

```blood
let document = neotales.dotenv.Document.new()
document.add_comment("generated config")?
document.add_variable("APP_NAME", "neotales")?
document.add_newline()
document.add_exported_variable("DEBUG", "true")?
document.add_quoted_variable("MOTD", "literal # kept", neotales.dotenv.QuoteStyle.Single)?
document.add_inline_comment("shown in examples")?
assert document.render() == "# generated config\nAPP_NAME=neotales\n\nexport DEBUG=true\nMOTD='literal # kept' # shown in examples"
assert document.to_exports() == "# generated config\nexport APP_NAME=neotales\n\nexport DEBUG=true\nexport MOTD='literal # kept' # shown in examples"
```

**Parse under explicit limits.** 📏 `parse_with_options` fails with `ParseError` when the input or node count exceeds the configured bound.

```blood
let bounded = neotales.dotenv.ParseOptions.new().with_max_input_bytes(3u64)
let code = try { neotales.dotenv.parse_with_options("APP=1\n", bounded)?; 0u64 } catch { neotales.dotenv.ParseError.InputTooLarge { len, limit } => len + limit, neotales.dotenv.ParseError.TooManyNodes { .. } => 0u64 }
assert code == 9u64
let node_bounded = neotales.dotenv.ParseOptions.new().with_max_nodes(1u64)
let document = neotales.dotenv.parse_with_options("A=1", node_bounded)?
assert document.get("A") == .Some("1")
```

## Licence

[MIT](../../LICENSE.md)
