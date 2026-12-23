# neotales.config (Blood)

Layered configuration: ordered sources merge into one immutable,
interpolation-resolved snapshot. Later layers win per key; maps merge
recursively, everything else (scalars, lists, `null`) replaces.
Secrets loaded from KeePass or a vault — or marked explicitly — are
always redacted as `***` in descriptions, dumps, and JSON output, and
error values never carry a configuration value.

This package lives at `lib/config` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/config
```

It depends on `neotales.os.env`, `neotales.dotenv`,
`neotales.keepass`, and `neotales.vaults`. JSON is parsed with Blood's
`std.json`; JSONC comments and trailing commas are stripped first.

## Layering and typed reads

```blood
pub fn demo() -> neotales.config.Config fails { neotales.config.ConfigError } {
    let b = neotales.config.ConfigBuilder.new()
    b.add_defaults([("app", neotales.config.ConfigValue.Map([
        ("name", neotales.config.ConfigValue.Str("demo")),
        ("port", neotales.config.ConfigValue.Int(8080)),
    ]))])?
    b.add_json("{\"app\": {\"port\": 9090}}")?
    let c = b.build()?
    // c.get_str("app.name") == .Some("demo")
    // c.get_i64("app.port") == .Some(9090)        (json layer wins)
    // c.provenance("app.port") == .Some("json")
    // c.provenance("app.name") == .Some("defaults")
    c
}
```

Layer names must be unique and non-empty; duplicate or empty names
fail with `InvalidSource`. Typed reads are strict: a string is never
parsed as a number, an integer is never read as a plain string, and a
secret is readable only through `get_secret`/`require_secret`.
`get_f64` widens integers. `require_*` variants fail with `Missing`,
`WrongType`, `InvalidPath`, or `SecretRequired` — distinct variants,
never carrying a value.

## Interpolation

String values may reference other keys across the merged layers;
references resolve once at `build()`:

```blood
// defaults: host = "localhost", port = Int(8080)
// over:     url = "http://${host}:${port}", label = "${missing:-fallback}"
// built:    url == "http://localhost:8080", label == "fallback"
```

`${path:-default}` uses the default when `path` is absent; a missing
reference without a default fails the build. `$${` escapes to a
literal `${`. Reference cycles fail with `InterpolationCycle`.
Referencing a secret promotes the referencing string to a `Secret`,
so it stays redacted everywhere.

## Sources

| Method | Layer | Notes |
| --- | --- | --- |
| `add_defaults(map)` / `add_memory(name, map)` / `add_layer(name, value)` | given | root must be a map |
| `add_json(text)` / `add_json_named` | `json` | top level must be an object; numbers keep int/float types |
| `add_jsonc(text)` | `jsonc` | `//` and `/* */` comments, trailing commas |
| `add_json_file(path, required)` / `add_jsonc_file` | `json-file` / `jsonc-file` | `required: false` tolerates a missing file |
| `add_dotenv(text)` | `dotenv` | via `neotales.dotenv`; last assignment wins |
| `add_dotenv_file(path, required)` | `dotenv-file` | |
| `add_ini(text)` / `add_properties(text)` | `ini` / `properties` | `[section]` nesting on `.` |
| `add_ini_file(path, required)` | `ini-file` | |
| `add_env(prefix, separator)` | `env` | process env via `neotales.os.env` |
| `add_env_entries(entries, prefix, separator)` / `add_env_from(env, …)` | `env` | pure/testable forms |

Environment normalization: strip `prefix` (exact, then
case-insensitive), split the rest on `separator` (empty means `_`),
lowercase each segment. With prefix `APP_` and separator `_`,
`APP_HTTP_PORT=8080` becomes `http.port = Int(8080)`. Text scalars
from env, dotenv, and INI sources are coerced: `null`, `true`/
`false`, integer and float literals become typed values; everything
else stays a string. YAML and TOML are deliberately not parsed —
use JSON/JSONC for structured documents and INI for the simple
nested-key niche.

## Secrets: KeePass and vaults

```blood
pub fn with_secrets() -> neotales.config.Config needs { std.sys.Fs, neotales.vaults.Vault } fails { neotales.config.ConfigError } {
    let b = neotales.config.ConfigBuilder.new()
    b.add_keepass("vault.kdbx", "correct horse", "kp")?
    b.add_vault(["api/token"], "secrets")?
    let c = b.build()?
    // c.require_secret("kp.Finance.Checking.password")?
    // c.require_secret("secrets.api.token")?
    // c.dump() shows kp.…password = "***" — never the value.
    c
}
```

- `add_keepass_db(db, prefix)` / `keepass_db_to_map(db, prefix)`:
  group and entry-title segments nest under `prefix`; each entry is a
  map of fields with lowercased keys. The `Password` field and every
  protected field become `Secret`; other fields stay plain strings.
- `add_vault(keys, prefix)` reads through the provided
  `neotales.vaults.Vault` service (any backend layer, including an
  in-memory test layer) and marks every value `Secret`.
  `add_vault_local(vault, keys, prefix)` is the concrete
  `LocalJsonVault` counterpart. Vault keys split on `/` and `.`.
- `add_secrets(pairs, prefix)` adds already-read secrets directly.

## Redacted output and provenance

`Config.describe()`, `Config.dump()`/`dump_redacted()`,
`Config.snapshot_redacted()`, and `Config.to_json_redacted()` are the
only renderings offered, and all of them replace secrets with `***`
(`to_json_redacted` is the only JSON encoder, on purpose).
`provenance(path)` / `origin(path)` and `provenances()` report which
layer introduced or last replaced each node; replacing a subtree
drops the provenance below it. `flatten()` lists every leaf by
dotted path (list elements by decimal index, e.g. `items.0`).

## Tests

```sh
blood test lib/config
```

Covered: layer precedence and deep merge, duplicate-layer rejection,
JSON and JSONC (including comment stripping inside strings), file
sources with required/optional behaviour, dotenv, INI/properties,
env prefix/separator normalization (entries, `Environment`, and the
real process environment), interpolation with defaults and cycle
detection, secret promotion and redaction in every rendering,
KeePass database and file integration, and both vault paths
(in-memory `Vault` service layer and `LocalJsonVault` on `MemFs`).
