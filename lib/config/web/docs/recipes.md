# Recipes

`neotales.config.web` loads a `neotales.web.WebConfig` from a
`neotales.config` snapshot and exposes a strictly non-secret diagnostics
snapshot. Keeping this package separate isolates the `neotales.vaults`
FFI capabilities that `neotales.config` carries from pure web consumers.

## Load a WebConfig from a snapshot

```blood
let builder = neotales.config.ConfigBuilder.new()
builder.add_json("{\"web\":{\"bind_addr\":\"127.0.0.1:8080\"}}")?
let config = builder.build()?
let loaded = neotales.config.web.load_loaded_web_config(config, "web.")?
assert loaded.bind_port() == .Some(8080u16)
let web_cfg: neotales.web.WebConfig = loaded.web.clone()
```

`load_web_config(cfg, prefix)` returns just the `WebConfig`;
`load_loaded_web_config(cfg, prefix)` also returns `bind_addr`,
`bind_port()` and the Inertia version from the same tree. The prefix is
`"web."`, `"web"` or `""` (bare keys at the root). `require_web_config`
fails when no recognised web keys are present. The struct form,
`WebConfigBridge.new("web.").load(cfg)?`, `.load_full(cfg)?` and
`.require(cfg)?`, carries the prefix for you; `WebConfigBridge.default()`
uses `"web."`.

Recognised keys under the prefix include `bind_addr`, `host.allowlist`
(or a comma string under `host`), `cookie.secret`, `csrf.secret` and
`csrf.cookie_name`, `session.cookie_name`, `cors.allowed_origins` and
`cors.credentials`, `proxy.trusted`, `compression.enabled`, `level` and
`min_bytes`, `body_limit`, `rate_limit.enabled` and `burst`, and
`inertia.version`. Cookie and CSRF secrets must be secret values
(`ConfigValue.Secret`) or plain strings under those exact keys; a secret
placed under any other recognised key fails with `ConfigWebError`, and
invalid recognised values (bad port, bad level) fail the same way.
Unknown keys are ignored.

## Provide the config as a service layer

```blood
provide { neotales.config.web.AppConfig.FromConfig(move config, "web.") } {
    // handlers that need AppConfig read the loaded snapshot here
}
```

Layers: `AppConfig.FromConfig(cfg, prefix)`, `AppConfig.Static(web_cfg)`
and `AppConfig.StaticLoaded(loaded_cfg)`. The snapshot route below needs
one of these provided.

## Take a non-secret snapshot for diagnostics

```blood
let snapshot = neotales.config.web.NonSecretSnapshot.from_config(config)
assert snapshot.has("web.bind_addr")
assert snapshot.get("web.cookie.secret") == .None
```

`NonSecretSnapshot` drops every `ConfigValue.Secret` entry and every key
that looks sensitive (`is_sensitive_key`, `value_looks_secret`): names
containing password, secret, token or key segments, plus values that look
like secrets. `snapshot.to_json()`, `.entries()`, `.keys()`, `.len()` and
`.describe()` render the safe remainder. `WebConfigBridge.snapshot(cfg)`
is the struct form. `snapshot_response(snapshot)` wraps it as an
`http.Response`.

## Mount the snapshot route

```blood
let router = neotales.web.WebRouter.new()
let (router2, ids) = neotales.config.web.mount_config_routes(mut router, "/config")
```

`mount_config_routes_at(mut router, prefix, base_id)` takes an explicit
route-id base (`RT_CONFIG_SNAPSHOT` is the single route offset).
Dispatch in `handle_ctx` with `dispatch_config_route(mut ctx, ids)`;
`handle_config_snapshot(mut ctx)` is the direct handler form. The route
returns only the non-secret snapshot: mount it where operators, not
public callers, can reach it, and guard it in your layer if it serves
real traffic.

## Map bridge errors to web errors

```blood
let loaded = match (try neotales.config.web.load_loaded_web_config(cfg, "web.")) {
    .Ok(v) => v,
    .Err(err) => fail err.to_web_error(),
}
```

`ConfigWebError.from_config_error(err)` wraps a `neotales.config.ConfigError`
from the underlying snapshot build. `.describe(err)`, `.http_status(err)`
and `.to_response(err)` render the error for a handler.
