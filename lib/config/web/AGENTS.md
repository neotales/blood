# neotales.config.web — agent guide

The seam joining `neotales.config` (layered snapshots, secret
marking) to `neotales.web` (pure `WebConfig`). Read `README.md`
first (key table, snapshot guarantee); this file is the
copy-pasteable contract. Only edit inside `lib/config/web/`
(plus the root `package.lock` entry `blood pkg lock` maintains).
**Blood has no imports** — full qualifiers everywhere
(`neotales.config.web.AppConfig`, `neotales.web.WebConfig`).

## Hard rules

- **Pre-alpha unaudited.** Never present as production-ready.
- **No secret ever leaks.** `ConfigWebError` carries key names and
  fixed labels only — never a value. `to_web_error()` uses fixed
  messages; `describe()` never interpolates a config value (keys
  are JSON-escaped when they contain control bytes, quotes,
  backslashes, or `=`).
  `NonSecretSnapshot` redacts `Secret` values *and* deny-pattern
  keys (`secret`, `password`, `passwd`, `passphrase`, `pwd`,
  `token`, `key`, `dsn`, `private`, `database_url`,
  `connection_string`, `connectionstring`, `conn_str`,
  `credential`, `authorization`, `bearer`, `auth_header`, `hmac`,
  `pepper`, service `*.url` keys; substring, case-insensitive)
  to `"***"` — including plain-string secrets — plus value-based
  secrets (`value_looks_secret`: PEM private keys, URLs with
  embedded `user:password@`, `Bearer`/`Basic` values).
  `snapshot_response` re-applies pattern redaction at render time.
- **Secrets accepted only at `cookie.secret` / `csrf.secret`.** A
  `Secret` at any other recognised key is `SecretViolation`.
- **Fail loudly, never silently default.** The bridge validates
  before `WebConfig.from_pairs` (which itself falls back silently):
  bad booleans/integers, compression `level > 9`, unparseable
  trusted-proxy rules, bogus `problem_policy`, malformed
  `bind_addr`, non-empty maps/nested lists under recognised keys,
  comma/control bytes in list elements and header/cookie keys,
  and invalid `csrf.canonical_origin` all fail the load.
- **Alias precedence.** Multiple spellings of one canonical key
  resolve by layer provenance (later layer wins; within a layer
  the canonical spelling wins) — list aliases replace, never
  concatenate.
- **Diagnostics route has no auth.** `handle_config_snapshot`
  performs no authentication (no auth dep by design). Mount behind
  the app's admin guard / loopback bind; say so in app docs.
- **`get` is internal-only.** `AppConfig.get` returns secret text
  verbatim for app-root use; render only `get_redacted`/`snapshot`.
- **FFI caps stay declared.** `neotales.config` dep carries
  `allow_ffi: true` + caps `[.Clock, .Fs, .Net, .Env, .Process,
  .Random, .Stdio]` (mirroring `lib/config`'s vaults dep). This is
  exactly why the package exists: pure `neotales.web` consumers
  never inherit them.

## Layout

| File | Contents |
|---|---|
| `src/error.blood` | `ConfigWebError` (`Load`/`Parse`/`Missing`/`InvalidValue`/`SecretViolation`), `describe`, `from_config_error`, `to_web_error`, `to_response` |
| `src/bridge.blood` | `WebConfigBridge` + `load_web_config`/`load_loaded_web_config`/`require_web_config`, `LoadedWebConfig` (`bind_port`), `NonSecretSnapshot` + `is_sensitive_key` + `snapshot_response` |
| `src/layer.blood` | `pub service AppConfig` (`web_config`/`loaded`/`get`/`get_redacted`/`snapshot`), layers `AppConfig.FromConfig(cfg, prefix)`, `AppConfig.Static(web_cfg)`, `AppConfig.StaticLoaded(loaded)` |
| `src/routes.blood` | `mount_config_routes_at(router, prefix, base_id) -> (router, ids)`, `mount_config_routes(router, prefix)` (id 0), `ConfigRouteIds`, `RT_CONFIG_SNAPSHOT`, `handle_config_snapshot(ctx)`, `dispatch_config_route(ctx, ids)` |
| `src/config_web_tests.blood` | zero-socket tests (memory/JSON/dotenv loads, prefix + aliases, invalid/secret failures, snapshot + HTTP redaction, both layers) |

## Exact signatures (most-used)

```blood
load_loaded_web_config(cfg: neotales.config.Config, prefix: str) -> LoadedWebConfig fails { ConfigWebError }
load_web_config(cfg, prefix) -> neotales.web.WebConfig          // same fails
require_web_config(cfg, prefix) -> LoadedWebConfig               // + Missing when prefix empty of keys
WebConfigBridge.new(prefix) / .default()                         // default prefix "web."
bridge.load(cfg) / .load_full(cfg) / .require(cfg) / .snapshot(cfg)
LoadedWebConfig { web, bind_addr = "", inertia = InertiaConfig {} }
snapshot_response(snapshot: NonSecretSnapshot) -> http.Response  // Cache-Control: no-store
NonSecretSnapshot.from_config(cfg) / .new(entries) / .from_pairs(entries)
AppConfig.web_config() needs { AppConfig } fails { ConfigWebError }
mount_config_routes_at(mut router, prefix, base_id) -> (WebRouter, ConfigRouteIds)
handle_config_snapshot(mut ctx) -> http.Response needs { AppConfig }
```

Recognised keys (relative to prefix): `bind_addr`, `host`
(`host.allowlist|allow_list|allowed|allowed_hosts`), `body_limit`,
`session.*`, `csrf.*` (incl. `canonical_origin`, `header_names`),
`cookie.secret`, `compression.*`, `proxy.trusted`
(`trusted_proxies|trusted_proxy`), `cors.origins`
(`allowed_origins|allow_origins|allowed_origin`), `cors.*`,
`security.*`, `rate.*` (`rate_limit.*`), `problem_policy`,
`inertia.version|root_title|root_id` (`root_id` defaults to
`"app"`). Full table: README.

## Wiring template

```blood
provide { std.sys.Host,
          neotales.config.web.AppConfig.FromConfig(cfg, "web."),
          neotales.web.AsExchange(loaded.web),
          neotales.web.SessionStore.Memory,
          neotales.web.EventSink.None, neotales.web.AuditEventHook.None } {
    neotales.web.serve_web(loaded.bind_port() ?? 8080u16)?
}
```

Mounting the diagnostics route in a `WebApp` layer:
`mount_config_routes_at(mut router, "/config", 900u32)` in
`register`, `dispatch_config_route(mut ctx, ConfigRouteIds.new(900u32))`
in `handle_ctx`.

## Blood idioms that bite here

- `let` is mutable — never `let mut`. Read-borrow params by default:
  pass bare values, **not** `.clone()` (lint `needless_clone` is
  zero-tolerance here); clone only into owned results/containers.
- **Layer `let` steps accept only simple steps** (constructors like
  `Shared.new_mutex`): struct literals and helper calls are
  refused (`layer_step`). Derive state inside methods instead —
  see `AppConfig.Static` (no layer lets at all).
- Layer captures that must be owned across calls take `move`
  (`AppConfig.FromConfig(move cfg, …)`); service impls read them
  bare (no `.clone()` of the capture).
- Service method overrides must keep the trait names exactly
  (`fn loaded()`, not `loaded_fn`).
- Catch arms name variants; `_ => ?` re-fails inside `fails` fns.
- `Config.flatten()` yields leaves: lists appear as
  `key.0`, `key.1`, … — the bridge regroups indexes for
  list-valued keys; the snapshot keeps indexed paths.

## Anti-patterns

- Editing snapshot entries by hand to "unredact" a value — build
  via `from_config`; `new()` always pattern-redacts.
- Rendering `AppConfig.get(...)` output (or any `Config` secret)
  into an HTTP response/log line.
- Feeding `WebConfig.from_pairs` directly from a config snapshot
  instead of the bridge (loses validation + secret placement).
- Mounting `/config/snapshot` anonymously on a public bind.
- Hardcoding real secrets in fixtures/docs — obvious test literals
  only, in tests. Never read a credential; hand reads to
  `system-admin`.
- Editing `lib/README.md` or root `AGENTS.md` for this package.

## Verification (must run, report exact output)

```sh
blood check
blood test lib/config/web/
blood lint lib/config/web/   # expect: ok: 0 lint findings
```

Commit on a task branch (never `main`/`master`; default branch
is `dev` upstream).
