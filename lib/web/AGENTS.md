# neotales.web — agent guide

Concise, copy-pasteable operating manual. User-facing prose lives in
`README.md`; deep dives in `docs/`. **Blood has no imports** — every name
below is used with its full qualifier (`neotales.web.X`, `http.Y`) or a
bare name inside `namespace neotales.web` code/tests.

## Package contract

- `lib/web/package.blood`: `Package { name: "neotales.web", ... }`, every
  file declares `namespace neotales.web;`.
- Deps: `http`, `ratelimit`, `cache`, `metrics` (`.Blood`), workspace
  `neotales.retry`, `neotales.resilience`, `neotales.uuid`. **Zero**
  `neotales.db` / `neotales.crypto` / `neotales.config` / FFI. Root
  grants for the `http` tree live in the workspace `workspace.blood`;
  `package.lock` is updated by `blood pkg lock` (root files — expected,
  toolchain-mandated, not a scope violation).
- Only edit inside `lib/web/` (plus the two root lock files above).

## Minimal app (manual dispatch) — verified pattern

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

pub fn main() fails { std.sys.IoError, http.RouteConflict, std.os.Errno } {
    provide { std.sys.Host, MyApp, neotales.web.AsExchange(cfg()), neotales.web.SessionStore.Memory, neotales.web.EventSink.None, neotales.web.AuditEventHook.None } {
        neotales.web.serve_web(8080)?
    }
}

fn cfg() -> neotales.web.WebConfig {
    neotales.web.WebConfig {
        csrf: neotales.web.CsrfConfig { secret: "from-your-secret-store" },
        cookie_secret: "also-from-your-secret-store",
        host_allowlist: ["example.com"],
    }
}
```

This is the exact shape exercised by `src/web_tests.blood` (`WebTestApp`).

### `@derive(http.Api)` alternative

Derived services generate their own `http.App` + typed client. Two honest
options (no fake nesting):

1. Serve the derived API as its own Exchange:
   `provide { MyApiLive, MyApi.App, http.Exchange.FromApp, /* Exchange middleware wrappers */ }`
   around it, and use `neotales.web` pure helpers
   (`apply_security_headers_head`, `csrf_check`, `WebError`, …) from
   hand-written layers. `AsExchange` is **not** in this stack.
2. Register the contract's paths in a `WebRouter` with
   `router.mount_api(prefix, MyApi.contract(), base_id, flags)` and
   dispatch by id in `handle_ctx` (you write the handlers).

## Middleware order cheatsheet

`check_head`: request-id/extras → host allowlist (`421`).
`handle`: rate limit → CORS preflight → session load → CSRF mint/check
(matched routes only) → dispatch → Inertia 303 rewrite →
compression → session/CSRF cookies (session only when dirty/created;
clearing cookie when destroyed) → CORS headers → `on_send`
(security headers + `X-Request-Id`) → access/metrics → `on_close`
evict extras. Per-route gates are `MiddlewareMask` fields; global
defaults are `WebConfig`. Full table: README + `docs/middleware-and-ctx.md`.

## Key signatures (exact)

```blood
// service contract (app.blood)
pub service WebApp {
    fn register(mut router: WebRouter)                      // record routes only
    fn handle_ctx(mut ctx: Ctx) -> http.Response            // dispatch by ctx.route_id()
    fn handle_outcome(mut ctx: Ctx) -> http.Outcome         // default: Reply(handle_ctx)
}
pub layer AsExchange(move cfg: WebConfig): http.Exchange
    needs { WebApp, SessionStore, EventSink, AuditEventHook, std.sys.Random, std.sys.Clock }
pub layer AsApp: http.App needs { WebApp }                  // routing only, no spine

// errors (error.blood): WebError.{BadRequest,Unauthorized,Forbidden,NotFound,
//   MethodNotAllowed,Conflict,MisdirectedRequest,PayloadTooLarge,
//   TooManyRequests,Validation,CsrfMismatch,BadJson,Internal}
//   impl http.Status, impl http.Problem; to_response(policy); Redact default.

// ctx extractors (ctx.blood): param/param_u64/param_named/param_named_u64,
//   query/query_all/query_u64, json<T>(), form/form_get, header, bearer,
//   cookie, signed_cookie, client_ip, request_id, request_id_u64, trace,
//   session(), session_mut (clone snapshot), set_session, destroy_session(),
//   session_get/set/delete, csrf_token, flash_get/set/delete,
//   principal_id/set_principal, full_url, method, path, target, route_id,
//   match_status.

// sessions (session.blood): pub service SessionStore default SessionStore.None
//   layers: SessionStore.None | .Memory (needs Random+Clock; capped/TTL)
//     | .MemoryBounded(max, ttl_secs) | .SignedCookie(secret) (needs Clock;
//     expiry-stamped, 4KiB-checked) | .SignedCookieWithTtl(secret, ttl_secs)
//     | .Cache(cfg). Spine saves only dirty/created/rotated sessions.

// csrf (csrf.blood): new_csrf_token(cfg) needs { std.sys.Random } fails { WebError }
//   verify_csrf_token(cfg, cookie, presented) -> bool   (ct_eq inside)
//   csrf_check(cfg, method, cookie, presented, origin, host, sec_fetch_site)
```

## `neotales.config` → `WebConfig` bootstrap recipe

`neotales.web` never depends on a config package. At the app root, map
your snapshot entries to pairs and decode once (unknown keys ignored,
last wins). Shape only — adapt the left side to your snapshot API:

```blood
fn web_config_from_app_config(snapshot: Vec<(str, str)>) -> neotales.web.WebConfig {
    let pairs: Vec<(str, str)> = Vec.new()
    for (key, value) in snapshot {
        pairs.push(("web.${key}", value.clone()))
    }
    // WebConfig.from_pairs reads un-prefixed keys; strip/map as needed:
    neotales.web.WebConfig.from_pairs(pairs_stripped)
}
```

Recognized `from_pairs` keys: `host` (comma list), `body_limit`,
`session.enabled|cookie_name|max_age_secs`, `csrf.enabled|cookie_name|secret|form_field|check_origin`,
`compression.enabled|min_bytes|level`, `proxy.trusted` (comma CIDRs),
`cors.origins|credentials|max_age_secs`, `security.hsts|hsts_max_age_secs|csp|csp_nonce|frame_options|referrer_policy`,
`rate.enabled|per_second|burst|max_keys|key_header`, `cookie.secret`,
`problem_policy` (`redact`|`include`). Secrets must come from the app's
secret source at startup — never commit literal secrets in fixtures.

## Zero-socket test template

```blood
test "my route works" {
    let cfg: neotales.web.WebConfig = neotales.web.WebConfig {
        csrf: neotales.web.CsrfConfig { secret: "test-csrf-secret" },
    }
    provide { MyApp, neotales.web.AsExchange(move cfg), neotales.web.SessionStore.Memory, neotales.web.EventSink.Memory, neotales.web.AuditEventHook.None, std.sys.Random.Fixed, std.sys.Clock.Fixed } {
        let client: neotales.web.TestClient = neotales.web.TestClient.new()?
        let res: http.TestRes = client.get("/")
        assert res.status == 200u16
        assert res.body_text()? == "home"
        assert neotales.web.EventSink.recorded().len() >= 1u64
    }
}
```

Cookies are not carried between calls: extract `Set-Cookie` values
(`res.headers_all("Set-Cookie")`) and replay them with `Cookie:` headers
(see `extract_cookie` in `web_tests.blood`). Outbound HTTP: stub with
`http.Client.Stub` + `http.ClientStubCtrl.on_get` (see the resilience
test). Worker routes run **inline** under loopback dispatch — assert the
handler result, and assert the `BodyPlan.Worker` registration purely via
`Router.policy`.

## Anti-patterns (explicit)

1. **Blocking work on the reactor.** DB queries, Argon2id, filesystem
   walks inside `handle_ctx` stall every connection. Mark the route
   `MiddlewareMask { worker: true }` and provide a worker lane.
2. **Expecting `provide` inside middleware to rebind handlers.**
   Exchange-spine services bind lexically; `Ctx` snapshot + explicit
   service calls are the mechanism (`principal_id`, session, …).
3. **Closures in props or route tables.** Blood closures are
   second-class. Dispatch by route id; compute props conditionally
   with `wants_optional`/`wants_deferred` (kind-aware; plain
   `wants_prop` is `true` on full loads) instead of lazy closures.
4. **Raw error strings / `5xx` detail to clients.** Always convert via
   `WebError.to_response(ProblemPolicy.production())` (Redact). Internal
   messages are log-only.
5. **`as` casts, bare `Some(x)`/`Ok(x)`, `let mut`, `::` paths.**
   Blood: `x.to_u64()`, `.Some(x)`/`Option.Some(x)`, plain `let` (mutable
   until borrowed), dotted paths only.
6. **Trusting `X-Forwarded-For` without a trusted peer.** The header is
   only walked when the transport peer matches `ProxyConfig.trusted`;
   no peer (the spine passes `None`) or empty trust = ignore it (fail
   closed to `"unknown"`). Entries left of the first untrusted hop are
   attacker-claimable — never ACL on them.
7. **Compression on secret-reflecting pages (BREACH).** Keep compression
   off globally; opt in per public route via the mask.
8. **Empty secrets.** `csrf.secret == ""` fails every mutation closed;
   `cookie_secret == ""` disables `signed_cookie`. Set both from the
   secret store at startup; never hardcode in committed fixtures beyond
   obviously-test values.
9. **CSRF-exempting browser routes.** `csrf: false` in a mask is for
   token-authenticated APIs only.
10. **Catching with `_ => ()` / `""` arms.** Lint flags silent catches;
    name the error variants (`WebError.CsrfMismatch`, …) or use `??`.
11. **`session_mut` mutation illusions.** It returns a clone snapshot —
    use `session_set`/`set_session`.
12. **Committing secrets, hostnames, or paths outside the project** in
    source, fixtures, or logs. Refer to keys; the read belongs to the
    app root.

## Gates (run all three; report exact output)

```sh
blood check
blood test lib/web/
blood lint   # expect zero findings under lib/web/
```

Focused checks while iterating: `blood check lib/web/` is valid.
