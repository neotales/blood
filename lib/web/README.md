# neotales.web

A web framework layer over `pkg/http` with routing, request context, sessions, CSRF, middleware, and typed REST error and envelope replies.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/web --name neotales.web
```

The `http` dependency declares caps `[.Clock, .Fs, .Net, .Process, .Random, .Scheduler]`. Blood and `pkg/http` are pre-alpha and unaudited. Do not use this package in production.

## What you can do

**Register routes and reply.** 🌐 Blood has no imports, so names carry the `neotales.web.` prefix. Handlers dispatch on the route id that `register` assigned.

```blood
namespace app

layer MyApp: neotales.web.WebApp {
    fn register(mut router: neotales.web.WebRouter) {
        router.get("/", 0u32)
        router.get("/users/{id}", 1u32)
        router.post("/users", 2u32)
    }

    fn handle_ctx(mut ctx: neotales.web.Ctx) -> http.Response {
        match ctx.route_id() {
            0u32 => neotales.web.Reply.text(200u16, "home").into_response(),
            1u32 => {
                match (try ctx.param_named_u64("id")) {
                    .Ok(id) => neotales.web.Reply.text(200u16, "user ${id}").into_response(),
                    .Err(err) => neotales.web.Reply.problem_default(err).into_response(),
                }
            },
            2u32 => neotales.web.Reply.text(201u16, "created").into_response(),
            _ => neotales.web.unmatched_ctx_response(ctx),
        }
    }
}
```

**Return a success collection envelope.** 📦 `ApiCollection` renders `data`, `links`, and `meta`. `ApiMeta.from_trace` always sets `activityId` and `timestamp`. The collection syncs `pageSize` and `hasMore` from the items and `links.next`.

```blood
pub fn list_widgets(items: Vec<str>) -> neotales.web.Reply {
    let meta = neotales.web.ApiMeta.from_trace(
        neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
    )
        .with_total_count(42u64)
    let col = neotales.web.ApiCollection.new(
        items,
        neotales.web.ApiLinks.new("/widgets").with_next("/widgets?$skiptoken=abc"),
        meta,
    )
    neotales.web.Reply.api_collection(col)
}
```

**Return one error in two wire formats.** ⚠️ `Reply.api_error` sends `application/json`. `negotiate_error_media_type` returns `ProblemJson` only when `application/problem+json` appears explicitly with `q > 0` and a higher quality than `application/json`, or when `application/json` is absent. Missing, empty, wildcard, and `text/html` Accept values stay `Json`.

```blood
pub fn show_widget(accept: Option<str>) -> neotales.web.Reply {
    assert neotales.web.negotiate_error_media_type(.Some("application/json")) == neotales.web.ErrorMediaType.Json
    assert neotales.web.negotiate_error_media_type(.Some("application/problem+json")) == neotales.web.ErrorMediaType.ProblemJson

    let err = neotales.web.ApiError.new(
        neotales.web.ApiErrorCode.NotFound,
        "resource.not_found",
        "No widget with that id.",
        neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
    )
        .with_target("widget-9")
        .with_detail("InvalidField", "The widget field is required.", .Some("name"))
        .with_docs_base("https://api.example/errors")
    neotales.web.Reply.api_error_negotiated(err, accept, "/api/v1/widgets/widget-9")
}
```

**Convert a `WebError` in one call.** `Reply.rest_error` maps the `WebError` to an `ApiError`, negotiates the media type, and sets `Vary: Accept` and `ActivityId`. It also sets `Retry-After` on 429 and `Allow` on 405.

```blood
pub fn validation_reply(bag: neotales.web.ValidationErrors, accept: Option<str>) -> neotales.web.Reply {
    neotales.web.Reply.rest_error(
        neotales.web.WebError.Validation(bag),
        accept,
        "/api/v1/widgets",
        neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
    )
}
```

**Start long-running work and poll it.** ⏳ `Reply.api_accepted` returns 202 with `Location` at the operation and a `meta` only body. Poll the operation until `OperationStatus.is_terminal` returns true for `Succeeded`, `Failed`, or `Cancelled`.

```blood
pub fn start_export() -> neotales.web.Reply {
    let meta = neotales.web.ApiMeta.from_trace(
        neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
    )
    neotales.web.Reply.api_accepted("https://api.example/operations/op-1", meta, .Some(5u64))
}

pub fn poll_export() -> neotales.web.Reply {
    let meta = neotales.web.ApiMeta.from_trace(
        neotales.web.ApiTrace.new("act-1", "2026-01-01T00:00:00Z"),
    )
    let op = neotales.web.ApiOperation.new(
        "op-1",
        "export",
        neotales.web.OperationStatus.Running,
        "2026-01-01T00:00:00Z",
        "https://api.example/operations/op-1",
    )
        .with_progress(neotales.web.OperationProgress.new(40u8).with_phase("indexing"))
    assert !neotales.web.OperationStatus.is_terminal(op.status)
    neotales.web.Reply.api_operation(op, meta)
}
```


**Docs.** Existing guides stay linked here: [Inertia protocol](docs/inertia.md), [middleware and Ctx](docs/middleware-and-ctx.md), [testing and workers](docs/testing-and-workers.md), plus [recipes](docs/recipes.md) for routing groups, validation, static assets, health and resilient outbound calls.

**Group routes and validate.** 🧭 `RouteGroup` scopes a prefix and middleware mask; `Validator` builds a `ValidationErrors` bag you send back with `Reply.rest_error`.

```blood
let router = neotales.web.WebRouter.new()
let group = neotales.web.RouteGroup.new("/api/v1", neotales.web.MiddlewareMask.api())
group.get(mut router, "/widgets/{id}", 1u32)
let v = neotales.web.Validator.new()
v.required("name", .Some(name))
v.min_len("name", name, 2u64)
let errors: neotales.web.ValidationErrors = v.finish()
```

**Serve static files and health probes.** 📦

```blood
let assets = neotales.web.StaticAssets.new()
assets.add_text("/robots.txt", "User-agent: *\n", "text/plain")
assert neotales.web.healthz_response().status == 200u16
```

## Licence

[MIT](../../LICENSE.md)
