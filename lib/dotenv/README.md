# neotales.dotenv

Parses and edits dotenv documents in memory while preserving comments, blank lines, quoting, spans, and key order.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/dotenv --name neotales.dotenv
```

This package does no file I/O and no `$NAME` interpolation. Callers read and write files themselves.

## What you can do

**Parse and look values up.** 📄 Duplicate keys keep the last value from `get()`; `occurrence_count()` reports repeats.

```blood
let document = neotales.dotenv.parse("# app\nAPP_NAME='neotales' # label\nDEBUG=true\nDEBUG=false\n")
assert document.get("DEBUG") == .Some("false")
assert document.occurrence_count("DEBUG") == 2u64
assert document.comments() == ["app", "label"]
```

**Keep quoting, export, and comment detail.** 🔎

```blood
let document = neotales.dotenv.parse("export A='x=#y' # keep\nB=\"p\\nq\"\n")
if document.get_assignment("A") is .Some(a) {
    assert a.exported
    assert a.value == "x=#y"
    assert a.quote == neotales.dotenv.QuoteStyle.Single
    assert a.inline_comment == .Some("keep")
}
assert document.get("B") == .Some("p\nq")
```

**Build or edit a document, then render it.** 🏗️

```blood
let document = neotales.dotenv.Document.new()
document.add_comment("generated config")?
document.add_variable("APP_NAME", "neotales")?
document.add_exported_variable("DEBUG", "true")?
assert document.render().contains("APP_NAME=neotales")
assert document.to_exports().contains("export APP_NAME=neotales")
```

**Parse under explicit limits.** 📏 `parse_with_options` fails with `ParseError` past the configured byte or node bounds. See [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../LICENSE.md)
