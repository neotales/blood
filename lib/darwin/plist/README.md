# neotales.darwin.plist

Parses and writes XML and binary Apple property lists with bounded input and output sizes.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/darwin/plist --name neotales.darwin.plist
```

## What you can do

**Read XML or binary data.** `parse` detects the `bplist00` header; typed accessors return `None` on a type mismatch. 📄

```blood
let value = neotales.darwin.plist.parse_xml("<plist version=\"1.0\"><dict><key>Label</key><string>worker</string></dict></plist>")?
assert value.get_string("Label") == .Some("worker")
```

**Write XML or binary data.** Output is capped at `MAX_PLIST_BYTES`.

```blood
let value = neotales.darwin.plist.PlistValue.new_dict([
    ("Label", .String("com.example.worker")),
    ("RunAtLoad", .Bool(true)),
])
let xml = neotales.darwin.plist.to_xml(value)?
let binary = neotales.darwin.plist.to_binary(value)?
```

## Licence

[MIT](../../../LICENSE.md)
