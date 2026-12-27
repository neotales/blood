# neotales.config.web

Loads `neotales.web.WebConfig` from a config snapshot and exposes a non-secret diagnostics snapshot.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/config/web --name neotales.config.web
```

The `neotales.config` dependency uses `allow_ffi: true` with caps `[.Clock, .Fs, .Net, .Env, .Process, .Random, .Stdio]`. Blood and `pkg/http` are pre-alpha and unaudited.

## What you can do ⚙️

**Load web settings.** Invalid recognized values fail with `ConfigWebError`; secret values are accepted only for cookie and CSRF secrets.

```blood
let builder = neotales.config.ConfigBuilder.new()
builder.add_json("{\"web\":{\"bind_addr\":\"127.0.0.1:8080\"}}")?
let config = builder.build()?
let loaded = neotales.config.web.load_loaded_web_config(config, "web.")?
```


**Take a non-secret snapshot.** 🔍 Secret values and sensitive-looking keys are dropped before anything renders.

```blood
let snapshot = neotales.config.web.NonSecretSnapshot.from_config(config)
assert snapshot.has("web.bind_addr")
```

**Mount the snapshot route.** The route is read-only and returns only that snapshot.

```blood
let router = neotales.web.WebRouter.new()
let (router2, ids) = neotales.config.web.mount_config_routes(mut router, "/config")
```

Docs: [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
