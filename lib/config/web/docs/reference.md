# Reference

Capability map for `neotales.config.web`, from its `src/` signatures.

## Supported

| Area | Surface |
| --- | --- |
| Loading | `load_web_config`, `load_loaded_web_config`, `require_web_config`, `WebConfigBridge.new(prefix)`, `.default()`, `.load`, `.load_full`, `.require`, `.snapshot` |
| Loaded result | `LoadedWebConfig` with `.web`, `.bind_addr`, `.bind_port()`, `.inertia` version |
| Non-secret snapshot | `NonSecretSnapshot.from_config`, `.from_pairs`, `.new`, `.get`, `.has`, `.keys`, `.entries`, `.len`, `.to_json`, `.describe`; `is_sensitive_key`, `value_looks_secret`, `pair_key_for` |
| Service layer | `AppConfig` service with `AppConfig.FromConfig`, `AppConfig.Static`, `AppConfig.StaticLoaded` |
| Snapshot route | `mount_config_routes`, `mount_config_routes_at`, `dispatch_config_route`, `handle_config_snapshot`, `ConfigRouteIds`, `RT_CONFIG_SNAPSHOT`, `snapshot_response` |
| Errors | `ConfigWebError.from_config_error`, `.describe`, `.http_status`, `.to_response`, `.to_web_error` |

Secret placement rule: cookie and CSRF secrets are accepted only under
their own keys (`cookie.secret`, `csrf.secret` under the prefix). A secret
value under any other recognised web key fails loading, as does an invalid
recognised value, instead of being silently dropped.

## Not yet supported

| Capability | Status |
| --- | --- |
| Writing config back (POST or PUT snapshot route) | The mounted route is a read-only snapshot; no write route in `src/` |
| Live reload of the snapshot | `AppConfig.FromConfig` loads once at layer construction; rebuild the layer to pick up changes |
| Non-web config sections | Bridge reads only the web prefix tree; other packages read their own sections from the same snapshot |
| Auth on the snapshot route | Not built in: guard the mount in your app layer |

Blood and `pkg/http` are pre-alpha and unaudited. Do not use this package
with production secrets beyond the cookie and CSRF values it loads.
