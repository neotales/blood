# Recipes

`neotales.config` merges layered sources into one immutable snapshot with
typed reads, dotted-path access, `${path}` and `${path:-default}`
interpolation, and secret redaction. Later layers override earlier ones:
maps merge recursively, lists and scalars replace.

## Merge layers and read typed values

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
assert c.get_i64_or("app.port", 80i64) == 9090i64
```

Source methods on `ConfigBuilder`: `add_defaults`, `add_memory(name,
pairs)`, `add_layer(name, value)`, `add_map(name, value)`, `add_json`,
`add_json_named`, `add_jsonc` (comments stripped), `add_ini`,
`add_dotenv`, `add_properties`, plus `*_file(path, required)` forms that
need `std.sys.Fs`. Environment sources: `add_env(prefix, separator)`
(needs `std.sys.Env`), `add_env_entries(entries, prefix, separator)` for
injected entries, and `add_env_from(env, prefix, separator)`.

Reads: `get`, `get_str`, `get_i64`, `get_f64`, `get_bool`, `get_list`,
`get_map`, `get_secret`, the `*_or` fallbacks, and the fallible `require*`
forms (`require_str` fails with `ConfigError.Missing`). `has(path)`,
`keys(path)`, `len(path)`, `origin(path)` and `provenance(path)` report
structure and which layer supplied a value.

## Resolve references

```blood
let b2 = neotales.config.ConfigBuilder.new()
b2.add_json("{\"host\":\"localhost\",\"url\":\"http://${host}:${port:-8080}\"}")?
let c2 = b2.build()?
assert c2.get_str("url") == .Some("http://localhost:8080")
```

`${path}` must resolve or build fails; `${path:-default}` uses the
default. A reference cycle fails with `ConfigError.InterpolationCycle`.
`$$` in a value is a literal dollar sign, not a reference.

## Load environment entries by prefix

```blood
let entries: Vec<(str, str)> = [("APP_HTTP__HOST", "example.test"), ("APP_MODE", "prod")]
let b3 = neotales.config.ConfigBuilder.new()
b3.add_env_entries(entries, "APP_", "_")?
let c3 = b3.build()?
assert c3.get_str("http.host") == .Some("example.test")
```

Prefix and separator: `APP_` is stripped, `_` separates path segments,
and keys are lowercased in the snapshot.

## Add secrets from a vault or a plain pair list

```blood
let b4 = neotales.config.ConfigBuilder.new()
b4.add_secrets([("db-password", "s3cret")], "secrets")?
b4.add_vault(["api/token", "db/password"], "secrets")?
let c4 = b4.build()?
assert c4.get_secret("secrets.db-password") == .Some("s3cret")
```

`add_vault(keys, prefix)` needs the `neotales.vaults.Vault` service;
`add_vault_local(vault, keys, prefix)` takes a `LocalJsonVault` directly.
`add_secrets` marks values with `ConfigValue.Secret`, which redacts them
in dumps. `Config.get_str` does not return secret values; use
`get_secret` or `require_secret` deliberately at the point of use.

KeePass sources: `add_keepass_db(db, prefix)` and
`add_keepass(db_path, password, prefix)`. Entry titles become nested keys
under the prefix.

## Inspect provenance and redacted dumps

```blood
assert c.origin("app.port") == .Some("json")
let redacted: str = c.to_json_redacted()
let flat: Vec<(str, neotales.config.ConfigValue)> = c.flatten()
assert c.provenance("app.port").is_some()
```

`dump()` and `describe()` show values; `dump_redacted()`,
`snapshot_redacted()` and `to_json_redacted()` replace every secret with
a marker. Use the redacted forms for logs and diagnostics routes. Note
the boundary: `ConfigValue.Secret(str)` holds an ordinary string that
cannot be zeroized on drop, and secret values remain in memory for the
snapshot lifetime.

## Build a config value by hand

```blood
let v: neotales.config.ConfigValue = neotales.config.ConfigValue.map([
    ("on", neotales.config.ConfigValue.Bool(true)),
    ("ratio", neotales.config.ConfigValue.Float(1.5)),
    ("tags", neotales.config.ConfigValue.list([neotales.config.ConfigValue.Str("a")])),
    ("token", neotales.config.ConfigValue.secret("hidden")),
])
assert v.is_map()
assert v.is_secret() == false
let token_value = neotales.config.ConfigValue.secret("hidden")
assert token_value.is_secret()
```

`ConfigValue.from_json(std.json.Value)` converts parsed JSON;
`scalar(text)` builds a one-value config entry for tests.
