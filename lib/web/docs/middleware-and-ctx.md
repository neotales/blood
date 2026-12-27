# Middleware and `Ctx` deep dive

This guide details what the `AsExchange` spine does at each phase, the
pure helpers behind it (usable from hand-written layers), the `Ctx`
extractor surface, and session rotation. All signatures are the real
ones in `src/`.

## Phase-by-phase behavior

### `check_head` (before the body is buffered)

1. **Request ID.** `request_id_for(flight, counter, incoming)`:
   `sanitize_request_id` keeps an inbound `X-Request-Id` only when it is
   1–128 visible-ASCII bytes (no spaces/controls, so no header
   injection); otherwise the spine mints `req-<flight>-<counter>`.
   Hand layers that prefer UUIDv7 can call `new_request_id_uuid()`
   (needs Clock + Random; fails closed to `WebError.Internal`).
2. **Extras.** A `RequestExtras` snapshot (request id, client IP —
   see below — a fresh random CSP nonce from `new_csp_nonce` (16 bytes
   from `std.sys.Random`), minted only when `cfg.security.csp_nonce`
   is on and the route sends security headers; the deprecated
   deterministic `csp_nonce_for` is not used by the spine, cookie
   secret from config) is stored in the `ExtrasStore` keyed by
   `meta.request_id`. The trusted-proxy set is built once at layer
   init, not per request.
3. **Host allowlist.** `request_host_allowed(req, allowlist)` compares
   registered hosts (port stripped, case-insensitive). Empty list =
   allow all. Miss → `421` problem response (CORS applied when the
   route mask allows it) plus an `EventSink.Error` event — before any
   body bytes are read.

### `handle` (dispatch pipeline)

1. **Rate limit.** When enabled for the route, `check_limiter_slot`
   runs one GCRA check keyed by `rate_key(key_header_value,
   client_ip)` at `meta.start_ns` — *before* the CORS preflight
   short-circuit, session load/mint, CSRF mint/sign, or body
   form-parsing, so preflight and mutation floods alike are rejected
   before CSPRNG/store/body costs. Denial answers `429` with
   `Retry-After` and `X-RateLimit-*` (no minted cookies), and emits
   `RateLimited`. A misconfigured limiter (`LimiterSlot.valid == false`)
   denies closed.
2. **CORS preflight.** When the route mask allows CORS (and the request
   was not rate-limited), `http.cors_preflight` answers
   `OPTIONS`+`Origin` with `204`.
3. **Session load.** When `session.enabled` and the mask allows it, the
   session cookie (`SessionConfig.cookie_name`) is loaded through the
   provided `SessionStore` (flash buckets already promoted by the
   store). A missing/invalid cookie mints a fresh shell
   (`new_session_id`, UUIDv4); entropy failure degrades to *no session*
   plus an error event rather than failing the request. The shell is
   persisted only if the handler dirties it (see step 7).
4. **CSRF mint.** When enabled for the route (and the secret is
   non-empty): a verified existing cookie yields its payload token;
   otherwise a fresh pair is minted (`new_csrf_token`) and its
   `Set-Cookie` is queued for the response.
5. **CSRF check.** Mutating methods on *matched* routes only
   (`meta.route_id != NO_ROUTE` — unmatched methods must answer
   `405`/fallback, not `419`):
   `csrf_check(cfg, method, cookie, presented, origin, host,
   sec_fetch_site)` — safe methods pass; `Sec-Fetch-Site: cross-site`
   always rejects; `Origin` must match `Host` when both are present
   (or the configured `CsrfConfig.canonical_origin` exactly, when set) —
   a present `Origin` with neither fails closed;
   the presented token (first configured header in `cfg.header_names`
   with a non-empty value, else the `cfg.form_field` form field of a
   urlencoded body) must constant-time-equal the verified cookie
   payload. Rejection emits `CsrfRejected` to both seams and answers `419`.
6. **Dispatch.** `WebApp.handle_outcome(mut ctx)` with a `Ctx` whose
   `req` is a clone of the dispatched request and whose `extras` is the
   spine snapshot. Unmatched `404`s dispatch to the fallback id when
   one is registered (`405`s never do).
7. **Post-processing (buffered replies).** Inertia `303` rewrite →
   compression (when `cfg.compression.enabled || flags.compress`) →
   session handling — `SessionStore.save` + `Set-Cookie` only when the
   handler dirtied/created/rotated the session (rotations also destroy
   the old id store-side); on `destroy_session()` the stored id is
   destroyed and the clearing cookie emitted instead → CSRF
   `Set-Cookie` (when minted) → CORS headers → metrics + access event.
   Streaming outcomes skip body post-processing (cookies are saved
   store-side regardless; they ride the next buffered reply).

### `on_send` / `on_close`

Security headers (from `security_headers_for`, mask-gated per route)
and the `X-Request-Id` response header are applied to *every* response
head — including `check_head` rejections, `404`/`405`s, SSE/Pull heads.
`on_close` evicts the extras entry for the flight.

## Client IP resolution

`resolve_client_ip(set, xff, peer)`:

- No peer → `"unknown"`: `X-Forwarded-For` is never trusted without a
  transport peer that matches `proxy.trusted` (fail closed).
- Present **untrusted** peer → peer wins, `X-Forwarded-For` ignored.
- **Trusted** peer → walk XFF right-to-left skipping trusted hops;
  first untrusted hop is the client; all-trusted → leftmost. Hops must
  be plausible IP literals (`is_plausible_ip_literal`: digits/hex/`.`/`:`
  only, ≤ 45 bytes); an implausible hop stops the walk at the peer.
- No source → `"unknown"` (never a guessed loopback address).

`http.Exchange` does not expose the transport peer in `RequestMeta`, so
the spine passes `peer = None` and, through the spine, `client_ip()` is
`"unknown"` until the transport grows a peer source (per-client rate
limiting then keys on `rate.key_header` or the shared `"unknown"`
bucket). Chain entries left of the first untrusted hop are
attacker-claimable: only the first untrusted hop is ever reported, and
never authorize on values left of that hop. `TrustedProxySet.from_strs`
parses `"10.0.0.0/8"`, exact IPv4 (`/32`), and exact IPv6 literals;
unparseable entries are dropped (fail closed).

## `Ctx` reference

| Method | Returns | Failure |
|---|---|---|
| `route_id()` / `match_status()` / `method()` / `path()` / `target()` | routing facts | — |
| `param(idx)` / `param_named(name)` | `Option<str>` | — |
| `param_u64(idx)` / `param_named_u64(name)` | `u64` | `WebError.BadRequest` |
| `query(key)` / `query_all(key)` | `Option<str>` / `Vec<str>` | — |
| `query_u64(key)` | `Option<u64>` | `WebError.BadRequest` on malformed |
| `json<T>()` | `T` | `WebError.BadJson` (body never echoed) |
| `form()` / `form_get(key)` | pairs / `Option<str>` | — |
| `header(name)` / `bearer()` | `Option<str>` | — |
| `cookie(name)` / `signed_cookie(name)` | `Option<str>` | — (tamper ≡ absent) |
| `client_ip()` / `request_id()` / `request_id_u64()` / `trace()` | resolved facts | — |
| `session()` / `session_get` / `session_set` / `session_delete` / `set_session` / `destroy_session()` | session access (mutations mark dirty; destroy clears store + cookie) | — |
| `session_mut()` | `Session` clone snapshot | `WebError.Internal` when none loaded |
| `csrf_token()` | current token (`""` when disabled) | — |
| `flash_get` / `flash_set` / `flash_delete` | flash buckets | — |
| `principal_id()` / `set_principal(id)` | auth principal | — |
| `full_url()` | `http://host/target` | — |

Query/form decoding uses `http.Form.parse` semantics (`+` = space,
`%XX` decoded, first value wins for single reads).

## Session rotation recipe (login)

```blood
// inside handle_ctx, after credentials verify:
match ctx.session() {
    .Some(session) => {
        let fresh: str = neotales.web.new_session_id()?
        SessionStore.destroy(session.id.clone())
        ctx.set_session(session.rotated(fresh))
        ctx.session_set("user_id", user_id)
    },
    .None => neotales.web.Reply.problem_default(neotales.web.WebError.internal("no session")).into_response(),
}
```

The spine then saves the rotated session and sets the new cookie;
the old id is destroyed in the store (fixation defeated). For
`SignedCookie` stores `destroy` is a no-op by design — rotation there
means re-signing under the new id (old cookies remain valid until
expiry; rotate the signing secret to invalidate globally).

## Using the pure helpers without `AsExchange`

Every spine step is a free function over plain values:

- `sanitize_request_id` / `request_id_for` — request ids.
- `host_allowed` / `request_host_allowed` / `misdirected_response` — host gate.
- `resolve_client_ip` / `TrustedProxySet` — client IP.
- `security_headers_for` / `apply_security_headers[_head]` — headers.
- `cors_preflight` / `apply_cors` — CORS (delegates to `pkg/http`).
- `csrf_check` / `verify_csrf_token` / `new_csrf_token` — CSRF.
- `new_rate_limiter` / `rate_check` / `rate_limited_response` — GCRA.
- `apply_compression` / `maybe_compress` — gzip gates.
- `access_record` / `format_access_jsonl` / `log_access` — logging.
- `negotiate_error_response` — JSON vs HTML vs Inertia errors.

`AccessLogWrap` is a ready-made `http.Exchange` wrapper emitting
`WebEvent.Access` around any inner Exchange (pair with
`EventSink`); `AsExchange` emits richer records (resolved IP,
principal) from inside the spine, so pick one per stack.
