# neotales.uuid

Parses and generates RFC 9562 UUIDs in canonical text and 16-byte forms.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/uuid --name neotales.uuid
```

## What you can do

**Parse and format identifiers.** Parsing accepts hyphenated, simple, braced, and `urn:uuid:` forms. 🆔

```blood
let id = neotales.uuid.Uuid.parse("6fa459ea-ee8a-3ca4-894e-db77e160355e")?
assert id.version() == 3u8
assert id.to_upper() == "6FA459EA-EE8A-3CA4-894E-DB77E160355E"
```

**Generate time-ordered identifiers.** Version 7 embeds the Unix millisecond timestamp; use version 4 when that timestamp must not be visible.

```blood
provide { std.sys.Random.Fixed, std.sys.Clock.Fixed } {
    let id = neotales.uuid.Uuid.v7()?
    assert id.version() == 7u8
    assert id.timestamp_ms() == .Some(0u64)
}
```

Blood crypto is pre-alpha and unaudited. Version 3 uses MD5 and remains for compatibility; prefer version 5 for name-based identifiers.

## Licence

[MIT](../../LICENSE.md)
