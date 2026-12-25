# neotales.config (Blood)

Layered configuration: ordered sources merge into one immutable,
interpolation-resolved snapshot. Later layers win per key; maps merge
recursively, everything else (scalars, lists, `null`) replaces.
Secrets loaded from KeePass or a vault — or marked explicitly — are
always redacted as `***` in descriptions, dumps, and JSON output, and
error values never carry a configuration value (interpolation errors
carry only key paths and fixed labels). `Secret` values are opaque:
they are never interpolated, so a secret containing `${...}` is
preserved verbatim. Note `ConfigValue.Secret(str)` holds an ordinary
immutable `str` copy that cannot be volatile-zeroized on drop;
snapshots keep secret plaintext in memory for their lifetime.

This package lives at `lib/config` in the `neotales/blood` workspace:

```sh
# in a workspace checkout (no version tag is published for this package):
blood pkg add github:neotales/blood --path lib/config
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
`get_f64` widens integers (lossy for `|n| > 2^53`; use `require_i64`
for exact values). `get_*_or` fall back on absent, mistyped, secret,
or invalid-path reads. `require_*` variants fail with `Missing`,
`WrongType`, `InvalidPath`, or `SecretRequired` — distinct variants,
never carrying a value. Duplicate map keys in any layer are
deduplicated last-wins before merging, and non-finite floats and
trees deeper than 128 levels are rejected with `InvalidSource`.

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
literal `${`. Reference cycles fail with `InterpolationCycle`;
unterminated/empty/non-scalar references and references in `Secret`
values never leak text into errors (secrets are not interpolated at
all). Resolution is memoized and capped (reference depth 32, step
and per-string/aggregate output budgets), so diamond-DAG expansion
fails fast with `InterpolationMalformed` instead of blowing up.
Referencing a secret promotes the referencing string to a `Secret`,
so it stays redacted everywhere. A backslash-escaped path segment
(`a\.b`) addresses a literal `a.b` key.

## Sources

| Method | Layer | Notes |
| --- | --- | --- |
| `add_defaults(map)` / `add_memory(name, map)` / `add_layer(name, value)` | given | root must be a map |
| `add_json(text)` / `add_json_named` | `json` | top level must be an object; numbers keep int/float types; non-finite floats and integers outside `i64` are rejected, never rounded |
| `add_jsonc(text)` | `jsonc` | `//` and `/* */` comments, trailing commas |
| `add_json_file(path, required)` / `add_jsonc_file` / `add_json_file_named` | `json-file` / `jsonc-file` / given | bounded (16 MiB) no-follow regular-file reads; `required: false` tolerates only `NotFound` — permission/directory/symlink/oversized failures still fail with `Io` |
| `add_dotenv(text)` / `add_dotenv_named` | `dotenv` / given | via `neotales.dotenv` (bounded); last assignment wins; a malformed line rejects the whole file with `Parse` |
| `add_dotenv_file(path, required)` | `dotenv-file` | |
| `add_ini(text)` / `add_ini_named` / `add_properties(text)` | `ini` / given / `properties` | `[section]` nesting on `.`; bare lines, unterminated/empty (`[]`) headers, and shape conflicts fail with `Parse` |
| `add_ini_file(path, required)` | `ini-file` | |
| `add_jsonc_named` | given | strict block-comment scanning: unterminated `/*` or string fails with `Parse` |
| `add_env(prefix, separator)` | `env` | process env via `neotales.os.env` |
| `add_env_entries(entries, prefix, separator)` / `add_env_from(env, …)` | `env` | pure/testable forms |

Environment normalization: entries are sorted by original key
first (so case-fold/separator collisions resolve deterministically),
`prefix` is stripped (exact, then case-insensitive), the rest splits
on `separator` (empty means `_`), and each segment is lowercased.
`add_env` reads the process environment with the strict
`neotales.os.env.vars()` reader: a non-UTF-8 variable fails the load
instead of being silently dropped. Shape-conflicting keys
(`APP_DB=x` plus `APP_DB_HOST=y`) fail with `InvalidSource`. With prefix `APP_` and separator `_`,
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
  The recycle-bin group (`meta.recycle_bin_uuid` when enabled) is
  skipped, and `add_keepass` wipes its `Credentials` after use and
  pre-checks the database file with a bounded no-follow read
  (16 MiB cap).
- `add_vault(keys, prefix)` reads through the provided
  `neotales.vaults.Vault` service (any backend layer, including an
  in-memory test layer) and marks every value `Secret`.
  `add_vault_local(vault, keys, prefix)` is the concrete
  `LocalJsonVault` counterpart. Vault keys split on `/` and `.`;
  empty or separator-only keys (`""`, `"/"`, `"."`) fail with
  `Vault` before any lookup, and each fetched `SecretValue` is
  wiped after copying its text.
- `add_secrets(pairs, prefix)` adds already-read secrets directly.

## Redacted output and provenance

`Config.describe()`, `Config.dump()`/`dump_redacted()`,
`Config.snapshot_redacted()`, and `Config.to_json_redacted()` are the
only renderings offered, and all of them replace secrets with `***`
(`to_json_redacted` is the only JSON encoder, on purpose).
`provenance(path)` / `origin(path)` and `provenances()` report which
layer introduced or last replaced each node; replacing a subtree
drops the provenance below it. Provenance is keyed by path segments,
so a literal `a.b` key never collides with the nested path `a.b`
(the escaped spelling `a\.b` addresses it), and a map key `"0"`
never collides with a list index. `flatten()` lists every leaf by
dotted path (list elements by decimal index, e.g. `items.0`); empty
maps and empty lists are leaves, and a root list emits the empty
path. `flatten()` returns raw values — including `Secret`
plaintext, which the `neotales.config.web` bridge relies on — so
never log its output directly.

## Tests

```sh
blood test lib/config
```

Covered: layer precedence and deep merge (including duplicate-key
deduplication and literal-dot provenance), duplicate-layer
rejection, JSON/JSONC strictness (unrepresentable numbers,
unterminated comments, stray commas, control-char escaping, depth
caps), file sources with bounded required/optional behaviour
(directory and symlink failures fail even when optional), dotenv
and INI malformed-line/BOM handling, env prefix/separator
normalization with deterministic ordering (entries, `Environment`,
and `add_env` over a fixed test environment), interpolation with
defaults, cycle detection, secret opacity, and expansion caps,
secret promotion and redaction in every rendering, KeePass
database/file integration including recycle-bin skipping, and both
vault paths (in-memory `Vault` service layer and `LocalJsonVault`
on `MemFs`).
