# neotales.uuid

Parses and generates RFC 9562 UUIDs in canonical text and 16-byte forms, including deterministic v3 and v5 and time-ordered v7.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/uuid --name neotales.uuid
```

## What you can do

**Parse and format identifiers.** 🆔 Parsing accepts hyphenated, simple, braced, and `urn:uuid:` forms, case-insensitively for hex and the URN prefix. Surrounding whitespace is not trimmed.

```blood
let id = neotales.uuid.Uuid.parse("6fa459ea-ee8a-3ca4-894e-db77e160355e")?
assert id.version() == 3u8
assert id.to_upper() == "6FA459EA-EE8A-3CA4-894E-DB77E160355E"
assert id.to_urn() == "urn:uuid:6fa459ea-ee8a-3ca4-894e-db77e160355e"
```

**Generate name-based identifiers.** 🧭 Version 5 (SHA-1) is the default choice; version 3 (MD5) remains for compatibility.

```blood
let id = neotales.uuid.Uuid.v5(neotales.uuid.NAMESPACE_DNS, b"www.example.com")
assert id.to_hyphenated() == "2ed6657d-e927-568b-95e1-2665a8aea6a2"
```

**Generate time-ordered identifiers.** Version 7 embeds the Unix millisecond timestamp, so values sort by time. Anyone holding the id can read that millisecond; use version 4 for identifiers exposed to untrusted parties.

```blood
provide { std.sys.Random.Fixed, std.sys.Clock.Fixed } {
    let id = neotales.uuid.Uuid.v7()?
    assert id.version() == 7u8
    assert id.timestamp_ms() == .Some(0u64)
}
```

Blood crypto is pre-alpha and unaudited. Details in [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../LICENSE.md)
