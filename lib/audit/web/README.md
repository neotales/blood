# neotales.audit.web

Maps web events to audit records and mounts a tenant-scoped audit history endpoint.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/audit/web --name neotales.audit.web
```

## What you can do

**Bridge web events to the audit pipeline.** Security events are recorded by default; access events are opt-in. ✨

```blood
let cfg = neotales.audit.web.AuditWebConfig.new()
assert !cfg.emit_access_events
```

`neotales.audit.web` uses `neotales.audit` and `neotales.web`. Synchronous sinks run on the request thread; use a buffered sink for live reactors.


**Record from a handler.** 🧾 `record_http_audit` stamps request id, IP, principal and trace context from the `Ctx` onto the record.

```blood
let report = neotales.audit.web.record_http_audit(
    bridge, ctx, "http.probe", .Ok, .Some("{\"action\":\"probe\"}"))?
```

**Mount the history endpoint.** 📜 Read-only, tenant scoped, page limits clamped by the config.

```blood
let router = neotales.web.WebRouter.new()
let (router2, ids) = neotales.audit.web.mount_audit_routes(mut router, "/audit", true)
```

Docs: [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
