# neotales.config.web

> **Pre-alpha.** Blood and `pkg/http` are pre-alpha and unaudited. Do
> not use this package with production secrets.

The seam between [`neotales.config`](../README.md) (layered config
snapshots with vault/KeePass secret marking) and
[`neotales.web`](../../web/README.md) (the pure `WebConfig` framework
config): load a `neotales.web.WebConfig` from a config snapshot,
serve a strictly non-secret snapshot for diagnostics, and wire it
all through one small service, `AppConfig`.

## Why a separate package?

`neotales.web` deliberately has **zero** config/FFI dependencies —
secrets and wiring stay at the app root. `neotales.config`, on the
other hand, depends on `neotales.vaults` with `allow_ffi: true`.
This package is where the two meet, so apps that only need the pure
web framework never inherit the vault FFI capabilities, and the
config snapshot's secret markings can be honoured at exactly one
boundary. Deps: `neotales.config` (`allow_ffi`, caps
`[.Clock, .Fs, .Net, .Env, .Process, .Random, .Stdio]` — declared
cleanly, matching `lib/config`), `neotales.web`, `http`.

## Quickstart

Build the snapshot however you like (JSON, dotenv, KeePass, vault),
then load once at startup:

```blood
namespace app.main

fn main() fails { std.sys.IoError, http.RouteConflict, std.os.Errno, neotales.config.web.ConfigWebError } {
    let b = neotales.config.ConfigBuilder.new()
    b.add_json("{\"web\": {\"bind_addr\": \"127.0.0.1:8080\", \"host\": {\"allowlist\": [\"example.com\"]}}}")?
    let cfg = b.build()?
    let loaded = neotales.config.web.load_loaded_web_config(cfg.clone(), "web.")?
    provide { std.sys.Host,
              neotales.config.web.AppConfig.FromConfig(cfg, "web."),
              neotales.web.AsExchange(loaded.web),
              neotales.web.SessionStore.Memory,
              neotales.web.EventSink.None, neotales.web.AuditEventHook.None } {
        neotales.web.serve_web(loaded.bind_port() ?? 8080u16)?
    }
}
```

Only the `WebConfig` is needed for serving; `LoadedWebConfig` also
carries `bind_addr` and the `inertia.*` extras (below).

## Loading: `WebConfigBridge`

`WebConfigBridge.new(prefix)` / `WebConfigBridge.default()`
(prefix `"web."`), or the free functions
`load_web_config(cfg, prefix)` and `load_loaded_web_config(cfg,
prefix)`. The loader flattens the snapshot, validates every
recognised key, then feeds `neotales.web.WebConfig.from_pairs`.
Validation matters because `from_pairs` silently keeps defaults for
malformed input — here a bad boolean, a negative/out-of-range
integer, a compression `level` above 9, an unparseable trusted-proxy
rule, or a bogus `problem_policy` fails the load with
`ConfigWebError.InvalidValue` instead.

- **Prefix** `""` reads the config root; `"web."`/`"web"` read the
  `web.*` section (trailing dots normalised). Missing sections are
  fine (defaults); `require_web_config(cfg, prefix)` additionally
  fails with `Missing` when nothing exists under the prefix.
- **Secrets** (`neotales.config` `Secret` values) are accepted only
  at `cookie.secret` and `csrf.secret`. A secret at any other
  recognised key fails with `SecretViolation`; secrets at
  unrecognised keys are ignored by the loader.
- **Errors** never carry a configuration value: `ConfigWebError`
  (`Load` / `Parse` / `Missing` / `InvalidValue` / `SecretViolation`)
  holds key names and fixed labels only, and
  `ConfigWebError.to_web_error()` maps every variant to a fixed
  500 `WebError.Internal` (redacted at render). See
  `src/error.blood`.

### Key reference

Relative to the prefix. Canonical `from_pairs` keys are fed
through; aliases normalise onto them. List-valued keys accept a
config list (`web.cors.allowed_origins: ["https://a", …]`) or a
comma-separated string.

| Config key | `WebConfig` target | Notes |
| --- | --- | --- |
| `bind_addr` | — (`LoadedWebConfig.bind_addr`) | `host`, `host:port`, or `:port`; port validated 1–65535 |
| `host.allowlist` (alias `host`) | `host_allowlist` | list of hosts |
| `body_limit` | `body_limit` | unsigned bytes |
| `session.enabled`, `session.cookie_name`, `session.max_age_secs` | `session.*` | |
| `csrf.enabled`, `csrf.cookie_name`, `csrf.secret`, `csrf.form_field`, `csrf.check_origin` | `csrf.*` | `csrf.secret` may be a `Secret` |
| `cookie.secret` | `cookie_secret` | may be a `Secret` |
| `compression.enabled`, `compression.min_bytes`, `compression.level` | `compression.*` | level must be 0–9 |
| `proxy.trusted` (alias `proxy.trusted_proxies`) | `proxy.trusted` | each entry must parse as an `IpRule` |
| `cors.allowed_origins` (aliases `cors.origins`, `cors.allow_origins`) | `cors.allow_origins` | |
| `cors.credentials` (alias `cors.allow_credentials`), `cors.max_age_secs` | `cors.*` | |
| `security.hsts`, `security.hsts_max_age_secs`, `security.csp`, `security.csp_nonce`, `security.frame_options`, `security.referrer_policy` | `security.*` | |
| `rate.enabled`, `rate.per_second`, `rate.burst`, `rate.max_keys`, `rate.key_header` (`rate_limit.*` accepted) | `rate_limit.*` | |
| `problem_policy` | `problem_policy` | `"redact"` or `"include"` only |
| `inertia.version`, `inertia.root_title`, `inertia.root_id` | — (`LoadedWebConfig.inertia`) | `InertiaConfig` has no `WebConfig` field |

Unknown keys are ignored by the loader (they still appear, redacted
where applicable, in the snapshot below).

## The non-secret snapshot guarantee

`NonSecretSnapshot.from_config(cfg)` flattens every leaf and renders
each value as a string, with **two** independent redactions:

1. every `neotales.config` `Secret` value renders as `"***"`;
2. every value whose key matches a deny-pattern — lower-cased path
   containing `secret`, `password`, `token`, `key`, `dsn`, or
   `private` (`is_sensitive_key`) — renders as `"***"`, even when it
   was loaded as a plain string (the `vaelkeep` guarantee: a plain
   JSON `"db.password": "hunter2"` can never leak).

Matching is substring and fail-closed: `rate.key_header` is redacted
too (it is a header *name*, but the pattern cannot know that).
`snapshot_response(snapshot)` renders `{"config":{…},"redacted":true}`
as `application/json` (`Cache-Control: no-store`) and **re-applies**
pattern redaction at render time, so even a hand-built
`NonSecretSnapshot.new(entries)` cannot emit a deny-pattern value.
Entries accessors: `entries()`, `get(key)`, `has(key)`, `keys()`,
`to_json()`, `describe()`.

## `AppConfig` service wiring

```blood
pub service AppConfig {
    fn web_config() -> neotales.web.WebConfig fails { ConfigWebError }
    fn loaded() -> LoadedWebConfig fails { ConfigWebError }
    fn get(key: str) -> Option<str>
    fn get_redacted(key: str) -> Option<str>
    fn snapshot() -> NonSecretSnapshot
}
```

Layers:

- `AppConfig.FromConfig(cfg, prefix)` — keeps the snapshot, derives
  on each call, fails loudly on invalid values. `get(key)` is the
  deliberate internal read (full config path, then under the prefix;
  secrets verbatim — app-root use only, never render it).
  `get_redacted(key)` renders secret-marked and deny-pattern values
  as `"***"`.
- `AppConfig.Static(web_cfg)` — zero-IO test layer over a fixed
  `WebConfig`; `get` accepts canonical pair keys (`"cookie.secret"`,
  `"web.cookie.secret"`). `AppConfig.StaticLoaded(loaded)` also
  carries bind/Inertia extras.

## Diagnostics route

```blood
fn register(mut router: neotales.web.WebRouter) {
    let _copy = neotales.config.web.mount_config_routes_at(mut router, "/config", 900u32).0
}
fn handle_ctx(mut ctx: neotales.web.Ctx) -> http.Response {
    match neotales.config.web.dispatch_config_route(mut ctx, neotales.config.web.ConfigRouteIds.new(900u32)) {
        .Some(resp) => resp,
        _ => neotales.web.unmatched_ctx_response(ctx),
    }
}
```

`mount_config_routes(router, prefix)` registers
`GET <prefix>/snapshot` at route id 0 (prefer the `_at` form with an
explicit base); `handle_config_snapshot(ctx)` serves it from the
provided `AppConfig`. The route uses the API mask (no session/CSRF
cookies minted for a diagnostics read). **The handler performs no
authentication** — mount it behind your admin guard or a
loopback-only bind.

## Testing (zero sockets)

`AppConfig.Static` + `neotales.web.TestClient` over `AsExchange`
with fixed clock/random — no sockets anywhere. The package's own
`src/config_web_tests.blood` is the reference template: build a
`neotales.config.Config` in memory (or from JSON/dotenv text), load,
provide `AppConfig.FromConfig`/`Static` beside a test `WebApp` that
mounts the snapshot route, and assert status, `application/json`
content type, `"***"` redactions, and that no secret string appears
in the body.

## Gates

```sh
blood check
blood test lib/config/web/
blood lint lib/config/web/
```
