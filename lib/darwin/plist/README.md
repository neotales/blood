# neotales.darwin.plist

Parses and serializes Apple property lists in XML and binary (`bplist00`) form, with strict size, depth, object-count, and cycle bounds.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/darwin/plist --name neotales.darwin.plist
```

No dependencies, no FFI, and no I/O. Parsing and serialization are identical on Linux, macOS, and Windows.

## What you can do

**Parse XML or binary data.** `parse` detects the `bplist00` header; `parse_xml` and `parse_binary` pin one format. Typed accessors return `None` on a type mismatch instead of failing. 📄

```blood
pub fn read(xml: str) -> () fails { neotales.darwin.plist.PlistError } {
    let value = neotales.darwin.plist.parse_xml(xml)?
    assert value.get_string("Label") == .Some("com.example.worker")
    let again = neotales.darwin.plist.parse(value.to_xml()?)?
}
```

**Build values and write XML or binary.** `new_dict` and `new_array` assemble values, `to_xml` renders text, and `to_binary` renders `bplist00` bytes. Output is capped at `MAX_PLIST_BYTES`. 💾

```blood
pub fn doc() -> () fails { neotales.darwin.plist.PlistError } {
    let value = neotales.darwin.plist.PlistValue.new_dict([
        ("Label", .String("com.example.worker")),
        ("RunAtLoad", .Bool(true)),
    ])
    let xml = neotales.darwin.plist.to_xml(value)?
    let binary = neotales.darwin.plist.to_binary(value)?
}
```

**Read nested values with typed accessors.** `get_key`, `get_string`, `get_i64`, and `get_bool` dig into dicts, and `as_*` accessors project the other variants. 🔎

```blood
pub fn nested(root: neotales.darwin.plist.PlistValue) -> Option<str> {
    let items = root.get_key("Items") ?? .Array([])
    let arr = items.as_array() ?? []
    if arr.is_empty() { .None } else { arr[0].as_str() }
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
