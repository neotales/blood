# Reference

Capability map for `neotales.config`, from its `src/` signatures.

## Supported

| Area | Surface |
| --- | --- |
| Builder sources | `add_defaults`, `add_memory`, `add_layer`, `add_map`, `add_json`, `add_json_named`, `add_json_file`, `add_jsonc` and file forms, `add_ini` and file forms, `add_dotenv` and file forms, `add_properties`, `add_env`, `add_env_entries`, `add_env_from`, `add_secrets`, `add_secrets_named` |
| Vault and KeePass sources | `add_vault`, `add_vault_local`, `add_keepass`, `add_keepass_db`, `keepass_db_to_map`, `try_keepass_db_to_map` |
| Typed reads | `get`, `get_str`, `get_i64`, `get_f64`, `get_bool`, `get_list`, `get_map`, `get_secret`; `*_or` fallbacks; `require*` fallible forms |
| Structure | `has`, `keys`, `len`, `is_empty`, `flatten`, `root`, `Config.from_pairs`, `ConfigValue.map`, `.list`, `.from_pairs` |
| Provenance | `origin(path)`, `provenance(path)`, `provenances()`, `ConfigBuilder.layer_names()` |
| Interpolation | `${path}`, `${path:-default}`, cycle detection, malformed-reference errors (`ConfigError.InterpolationCycle`, `.InterpolationMissing`, `.InterpolationMalformed`) |
| Redaction | `dump_redacted`, `snapshot_redacted`, `to_json_redacted`, `ConfigValue.is_secret`, `ConfigValue.describe` |
| Merge rules | Maps merge recursively; lists and scalars replace; see `merge_values(base, overlay)` |
| Web bridge | Separate package `neotales.config.web` loads `neotales.web.WebConfig` from a snapshot |

Value model (`ConfigValue`): `.Null`, `.Bool`, `.Int`, `.Float`, `.Str`,
`.List`, `.Map`, `.Secret`. Paths are dot-separated (`app.port`);
`split_path(path)` validates a path and fails on empty segments.

## Not yet supported

| Capability | Status |
| --- | --- |
| YAML source format | No `add_yaml` in `src/`; use JSON, JSONC, INI, dotenv or properties |
| Live reload or watching sources | Snapshots are immutable after `build()`; build a new snapshot to pick up changes |
| Schema validation beyond typed reads and `require*` | No schema type in `src/`; validate at the consumer (for example `neotales.config.web` fails invalid web values) |
| Zeroization of secret strings | Not possible for `str` values; `Secret` marks redaction only |
| Remote config fetching (HTTP, Consul, etcd) | Not in `src/`; `neotales.vaults` covers secret stores, not general config backends |

Errors: `ConfigError.describe(err)` renders the failure. Parse failures,
missing paths, invalid paths and interpolation failures are distinct
variants; `require_str("absent")` fails with `ConfigError.Missing`.
