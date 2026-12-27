# neotales.config

Merges layered configuration sources into an immutable snapshot with typed reads and secret redaction.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/config --name neotales.config
```

The package depends on `neotales.os.env` and `neotales.vaults` with FFI enabled; declare `allow_ffi: true` for those dependencies.

## What you can do

**Merge layers and read typed values.** Later values override earlier ones. ⚙️

```blood
let b = neotales.config.ConfigBuilder.new()
b.add_defaults([("app", neotales.config.ConfigValue.Map([
    ("name", neotales.config.ConfigValue.Str("demo")),
    ("port", neotales.config.ConfigValue.Int(8080)),
]))])?
b.add_json("{\"app\": {\"port\": 9090}}")?
let c = b.build()?
assert c.get_str("app.name") == .Some("demo")
assert c.get_i64("app.port") == .Some(9090i64)
```

**Resolve references.** Missing paths can use a default, and cycles fail with `InterpolationCycle`.

```blood
let b = neotales.config.ConfigBuilder.new()
b.add_json("{\"host\":\"localhost\",\"url\":\"http://${host}:${port:-8080}\"}")?
let c = b.build()?
assert c.get_str("url") == .Some("http://localhost:8080")
```

Secret values remain in memory for the snapshot lifetime. `ConfigValue.Secret(str)` holds an ordinary string that cannot be zeroized on drop.

## Licence

[MIT](../../LICENSE.md)
