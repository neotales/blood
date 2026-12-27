# Inertia.js v1/v2 protocol guide

Implementation: `src/inertia.blood`. Tests in `web_tests.blood`
("Inertia pure protocol matrix", "Inertia over loopback…") exercise
every row below.

## Headers

| Header | Direction | Meaning |
|---|---|---|
| `X-Inertia: true` | both | visit is an Inertia XHR; response opts into JSON |
| `X-Inertia-Version` | request | client asset version |
| `X-Inertia-Partial-Data` | request | comma list of requested prop keys (`only`) |
| `X-Inertia-Partial-Component` | request | component being partially reloaded |
| `X-Inertia-Partial-Except` | request | comma list of prop keys to skip |
| `X-Inertia-Reset` | request | comma list of merge props to send in full |
| `X-Inertia-Error-Bag` | request | named error bag for this visit |
| `X-Inertia-Location` | response | `409` hard-navigation target |
| `Vary: X-Inertia` | response | merged, never clobbering other `Vary` tokens |

## Building pages

```blood
let page: neotales.web.InertiaPage = neotales.web.InertiaPage.new("Users/Index", "/users", "v1")
    .prop("users", users)                    // std.Json value, normal kind
    .prop_json("settings", "{\"theme\":\"dark\"}")
    .always("auth", auth_user)               // sent on every reload
    .optional("stats", stats)                // only when requested
    .defer_json("analytics", "chart", chart_json)
    .merge("feed")
    .deep_merge("settings")
    .with_shared(shared_props)
    .with_errors(errors, Option.None)
let resp: http.Response = neotales.web.respond_ctx(ctx, cfg, page)
```

Prop kinds:

- **Normal** — full loads always; partial reloads only when listed in
  `X-Inertia-Partial-Data` (or when `only` is empty, minus `except`).
- **Always** — every visit kind, partials included.
- **Optional** — full loads never; partials only when the key is
  requested explicitly.
- **Deferred(group)** (v2) — not in `props` on full loads; listed under
  `deferredProps: {group: [keys]}` (full visits only — partial reloads
  never re-emit it); sent when the key *or the group name* appears in
  `X-Inertia-Partial-Data`. `X-Inertia-Partial-Except` excludes
  optional and deferred props by key, like normal ones.

`merge(key)` / `deep_merge(key)` populate `mergeProps` /
`deepMergeProps` for included keys, minus keys named in
`X-Inertia-Reset` (those are sent in full). `encryptHistory` /
`clearHistory` (v2) come from the page or `InertiaConfig` defaults and
appear only when true.

**Compute lazily.** Blood props hold finished JSON, not closures. Gate
expensive work yourself:

```blood
let ireq = neotales.web.InertiaRequest.from_ctx(ctx)
let page = page.prop("users", cheap_users())
if neotales.web.wants_optional(ireq, "Users/Index", "stats") {
    page = page.optional("stats", expensive_stats())
}
```

(`optional` already excludes unrequested values from the wire, but the
gate above avoids computing them at all. Use the kind-aware helpers:
`wants_prop` is `true` on full loads (right for normal props, wrong for
optional ones), while `wants_optional`/`wants_deferred` are `false` on
full loads and honor `X-Inertia-Partial-Except`.)

## `respond` rules (in order)

1. **Version mismatch.** `GET` + Inertia + non-empty `cfg.version` +
   client version missing/different → `409`, empty body,
   `X-Inertia-Location: <full_url>`, `Vary` merged.
2. **Inertia visit** (`X-Inertia: true`) → `application/json` page
   object `{component, props, url, version}` plus `deferredProps` /
   `mergeProps` / `deepMergeProps` / history flags when present,
   `X-Inertia: true` response header, `Vary: X-Inertia` merged.
3. **Initial visit** → HTML root shell via `html.Buffer`:
   `<div id="{root_id}" data-page="{escaped page JSON}">` — attribute
   escaping is `html.Buffer.attr` (`& < > " '`), so prop content can never
   break out of the attribute. `head_tags`/`script_tags` are trusted
   app markup spliced verbatim; `root_title` is escaped text.
4. **Redirects.** `rewrite_redirect_response` turns `301`/`302` into
   `303` after PUT/PATCH/DELETE on Inertia visits (the spine applies
   it automatically). `location_ctx(ctx, url)` is the hard-redirect
   helper: Inertia → `409`+`X-Inertia-Location`, browser → `302`.

Partial semantics detail: a partial reload applies only when
`X-Inertia-Partial-Component` equals the page component; otherwise the
visit is treated as a full load (normal+always props).

## Errors and bags

`page.with_errors(errors, bag)` renders `props.errors`. When a bag is
in effect (request `X-Inertia-Error-Bag`, else the bag stored on the
page/`ValidationErrors`), the shape nests:
`props.errors = {<bag>: {field: [messages]}}`; otherwise
`props.errors = {field: [messages]}`. Status stays whatever
`with_status` set (default `200` — Inertia clients read the bag, they
do not treat it as HTTP failure).

For thrown `WebError`s, `negotiate_error_response(accept, ireq, …)`
(`mw_errors.blood`) routes: Inertia visits → `respond_error` error
page (`cfg.error_page` component, default `"Error"`; validation bags
preserved; `5xx` detail never leaked), HTML `Accept` → escaped HTML
error page, everything else → RFC 9457 problem JSON.

## Testing

```blood
let page: neotales.web.AssertablePage = neotales.web.AssertablePage.parse_test_res(res)
assert page.component() == Option.Some("Users/Index")
assert page.prop_str("user") == Option.Some("ada")
assert page.has_prop("auth")
assert !page.has_prop("stats")              // optional off on full load
assert page.has_deferred("chart")           // v2 pending group
assert page.merge_props() == ["feed"]
assert page.error_messages_bagged("login", "email") == ["The email field is required."]
```

`parse_response(http.Response)` works for pure `respond(...)` calls;
`parse_test_res(http.TestRes)` for loopback dispatch. Malformed bodies
parse to an empty page (assertions fail readably, never trap).
