# Testing and worker lanes

## Zero-socket testing

Two harnesses, both in-memory over the real `http` framing pipeline:

- `neotales.web.TestClient` — wraps `http.TestServer` (routes compiled
  once). `TestClient.new()` needs `{ http.Exchange }`; `call`, `get`,
  and `post_json<T>` dispatch `http.TestReq`s.
- `http.call_exchange(req)` — one-shot dispatch with a fresh session.

Canonical provide bundle for spine tests (from `web_tests.blood`):

```blood
let cfg: neotales.web.WebConfig = neotales.web.WebConfig {
    csrf: neotales.web.CsrfConfig { secret: "test-csrf-secret" },
    cookie_secret: "test-cookie-secret",
}
provide { MyApp, neotales.web.AsExchange(move cfg), neotales.web.SessionStore.Memory, neotales.web.EventSink.Memory, neotales.web.AuditEventHook.None, std.sys.Random.Fixed, std.sys.Clock.Fixed } {
    let client: neotales.web.TestClient = neotales.web.TestClient.new()?
    let res: http.TestRes = client.get("/")
    assert res.status == 200u16
}
```

Notes that bite:

- **Cookies are not carried.** Extract from `Set-Cookie`
  (`res.headers_all("Set-Cookie")`, find `name=value` up to `;`) and
  replay explicitly with `Cookie:` headers. The CSRF and session tests
  in `web_tests.blood` (`extract_cookie`) are the reference flow.
- **Flight ids restart per call.** Each `TestClient.call` uses a fresh
  exchange session (`request_id` starts at 1), so generated request ids
  and GCRA timing (`meta.start_ns`) are deterministic in tests.
- **`Fixed` layers need no host.** `std.sys.Random.Fixed` and
  `std.sys.Clock.Fixed` satisfy `AsExchange`'s `needs` without
  `std.sys.Host`. Production mains provide the host instead.
- **Outbound calls:** stub the client, never the network:
  `provide { http.Client.Stub(http.ClientStubConfig.empty()), std.sys.Clock.Fixed }`,
  register replies with `http.ClientStubCtrl.on_get(path, status, body)`,
  assert `http.ClientStubCtrl.request_count()` for attempt counts.
  Stub routes are persistent (same reply every match) — sequence
  behavior through breaker/bulkhead state, not reply queues.
- **Traps exit `101`.** A runtime trap in a handler kills the test
  process; invalid request data must flow through `WebError`, not
  indexing traps (e.g. `Vec.get` fails `NotFound`, slice bounds check
  first).

## Worker lanes (`BodyPlan.Worker`)

The HTTP reactor is single-threaded and non-suspending. Routes doing
blocking work (argon2, synchronous SQL drivers) must be marked:

```blood
router.add_with_flags(http.Method.Post, "/login", 5u32,
    neotales.web.MiddlewareMask { worker: true })
```

Behavior by environment:

| Environment | `worker: true` route |
|---|---|
| Loopback tests (`TestServer` / `call_exchange`) | runs **inline** in `handle` (assert handler output normally) |
| Live reactor + `http.WorkerLane.FromPool(pool)` | dispatched to the `WorkerPool`; handler result returns as the reply |
| Live reactor + `WorkerHandler.None` | `501 Not Implemented` |

Assert the plan purely when needed:
`router.policy(id)` yields a `PolicySummary` whose
`body_plan is http.BodyPlan.Worker { .. }` (see the router test).

Production wiring (shape; see `pkg/http` worker docs for
`WorkerPool.new`/`WorkerConfig` under `std.sys.Host`):

```blood
provide { std.sys.Host, MyApp, neotales.web.AsExchange(cfg), neotales.web.SessionStore.Memory, neotales.web.EventSink.None, neotales.web.AuditEventHook.None, http.WorkerLane.FromPool(pool) } {
// (`std.sys.Host` supplies the Random/Clock the spine and stores need.)
    neotales.web.serve_web(8080)?
}
```

Streaming outcomes follow the same single-shot rules: `Sse` under
loopback returns headers only (no reactor loop to drive the hub);
`Pull` truncates in single-shot dispatch; `Pipe` answers `501` without
a live `PipeLane`. Test those handlers' *construction* purely
(`Reply.sse_outcome` / `pull_outcome` / `pipe_outcome` shapes) and
their live behavior with real servers in app-owned integration tests.

## SSE / Pull / Pipe handlers

Override `handle_outcome` on your `WebApp` layer for streaming routes;
the default wraps `handle_ctx` in `Outcome.Reply`. Heads still pass
`AsExchange.on_send` (security headers + request id apply). Reply
cookies: session persistence still happens store-side, but buffered
post-processing (compression, cookies, CORS) applies to `Reply`
outcomes — set what you need on the `ResponseHead` for streams.
