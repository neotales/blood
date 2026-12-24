# neotales.notifications

Multi-sink alerting for Blood services: severity/category routing, bounded
deduplication, a bounded dispatch queue, decorrelated-jitter retries with
`Retry-After` handling, and fail-closed outbound HTTP sinks (webhook, Slack,
Discord, Teams, Gotify, ntfy, SMS, email) — all testable with zero sockets via
`http.Client.Stub`.

> Blood and its crypto/TLS are pre-alpha and unaudited (see the repo
> `AGENTS.md`). Do not use this package in production until the Wave 3
> security audit decision lands.

## Quick start

```blood
namespace app

test "alerts reach the memory sink" {
    let mem = neotales.notifications.MemorySink.new("audit")
    let probe = mem.shared()
    defer neotales.notifications.MemorySink.close(move probe)
    let router = neotales.notifications.AlertRouter.new()
        .with_rule(neotales.notifications.SinkRule.new(.Memory(mem)).with_min_severity(.Warn))
    defer neotales.notifications.AlertRouter.close(move router)
    provide { http.Client.Stub(http.ClientStubConfig.empty()), neotales.notifications.EmailTransport.None, std.Log.Null, std.sys.Clock.Fixed, std.sys.Random.Fixed } {
        let ev = neotales.notifications.AlertEvent.new(.Critical, "security.anomaly", "Password spray", "Elevated failures")?
            .with_source("auth-service")
            .with_dedupe_key("spray:203.0.113.0/24")
        let report = router.dispatch_now(ev, 1700000000u64)?
        assert report.delivered == 1u64
        assert probe.len() == 1u64
    }
}
```

`AlertRouter` and `MemorySink` are linear values (shared stores): register
`defer AlertRouter.close(move router)` / `defer MemorySink.close(move probe)`
in tests and at scope exits.

## Events

`AlertEvent` carries a UUIDv7 `id`, `severity` (`Debug < Info < Warn < Error <
Critical`), dot-delimited `category`, `title`, `summary`, `source`, ordered
`fields`, an optional `dedupe_key`, and `timestamp_unix`. Build with
`AlertEvent.new(...)` (needs `std.sys.Clock` + `std.sys.Random`) or the
deterministic `AlertEvent.at(id, ...)` constructor, then chain
`with_source` / `with_field` / `with_dedupe_key` / `with_timestamp`. Pass
already-redacted PII (masked emails, truncated IP subnets).

## Routing

- `SinkRule`: minimum severity plus dot-delimited category prefixes —
  `"security"` matches `"security.anomaly"` but not `"securityx"`. No
  prefixes means all categories.
- `DedupeConfig`: per-rule burst suppression for events with a `dedupe_key`,
  backed by a bounded `std.SecureMap` (TTL window, max entries, max key
  bytes; over-long keys are stored as a bounded prefix plus the first
  8 bytes of their SHA-256 fingerprint — 16 hex chars, 64 bits).
  Defaults: 60 s / 4096 entries / 256-byte keys.
  `DedupeConfig.disabled()` turns it off. An entry is recorded only
  after a delivery succeeds (or ends `Uncertain`, where a recipient
  may already have received it) — a total failure never suppresses
  the next attempt — and recording is per severity, so a `Critical`
  escalation is never suppressed by an earlier `Warn` delivery of
  the same key. `DedupeConfig.validate()` checks the entry/key
  bounds even when the window is `0`.
- `AlertRouter.new()` is effect-free with purely derived dedupe/PRNG
  seeds (predictable across processes). Where dedupe keys are
  attacker-controlled, use `AlertRouter.new_seeded()`, which draws
  the SipHash key and jitter seed from OS entropy (`std.sys.Random`).
- Bounded FIFO queue: `try_enqueue` fails `QueueFull` at capacity, `flush`
  drains in order, `shutdown` closes and drains. `dispatch_now` after
  shutdown fails `Closed`.
- Retries: transient errors retry with `neotales.retry` decorrelated jitter
  (default 250 ms–30 s, 2 retries). A `Retry-After` hint is honored as a
  floor and capped (default 120 s). Waits are *recorded* in
  `DispatchReport.waits_ms`, not slept — the synchronous router never blocks;
  embed it in a worker that schedules redispatch, or just accept immediate
  retries. `with_attempt_budget_ms` bounds summed waits per delivery.
- Timeouts are retried only when the sink's
  `SinkCapabilities.retry_on_timeout` is `true`; otherwise they become
  `Uncertain` (never resent).

## Sinks

| Sink | Transport | Notes |
|---|---|---|
| `LogSink` | `std.Log` | Provide a `log` layer (or `std.Log.Null`) at the root |
| `MemorySink` | shared in-memory store | Tests/inspection; `shared()` probe handle |
| `Webhook` | JSON POST | Optional HMAC-SHA256: `X-Signature-256` + replay-bound `X-Signature-256-Timestamped` (`X-Webhook-Timestamp`, `X-Webhook-Id`); signing refuses empty secrets, verification refuses empty secrets/`delivery_id`s with dot/whitespace/controls, future skew clamped to `min(max_age, 60)`; the timestamp bound is event occurrence time, so size receiver `max_age` for queueing delay |
| `Slack` | Incoming webhook | Escaped Block Kit JSON |
| `Discord` | Webhook | Severity-colored Embeds, ISO-8601 timestamps |
| `Teams` | Workflows webhook | Adaptive Card 1.4 |
| `Gotify` | `POST /message` | `X-Gotify-Key`, severity → priority 1/3/6/8/9 |
| `ntfy` | `POST /{topic}` | RFC-2047 `Title`, `Priority`/`Tags` headers, Bearer or Basic auth |
| `Twilio` SMS | Twilio Messages API | Form-encoded, Basic `sid:token`; multi-recipient ⇒ no timeout retry |
| Generic SMS | HTTP gateway JSON | `{from,to,body}` per recipient, optional Bearer |
| Email | `EmailTransport` seam | `retry_on_timeout == false` always (see below) |

Every sink also registers an `AlertSink` service layer
(`WebhookSink.Alert(sink)`, `SlackSink.Alert(sink)`, …) for single-sink
wiring via `send_alert(event)`. Sinks are values of the `Sink` enum held by
router rules; Blood services bind lexically, so a heterogeneous sink list
cannot be a trait object.

### Email

There is **no SMTP dependency**. `EmailSink` renders an `EmailMessage` and
hands it to the `EmailTransport` service you provide:

- `MemoryEmailTransport` — captures messages for tests.
- `LogEmailTransport` — renders to `std.Log` (staging).
- `EmailTransport.None` (default) — fails `Permanent` "not configured".

Provide a real SMTP or HTTP-API transport layer at your app root. All
built-in transports report `retry_on_timeout() == false`: SMTP can accept a
message (`250 OK`) and then stall on `QUIT`, so a timed-out send may already
have been delivered — the router converts it to `Uncertain` instead of
resending a duplicate.

## Transport security policy

`TransportSecurityPolicy` is fail-closed by default:

- HTTPS required (`allow_http: false`); embedded userinfo credentials refused.
- Private/loopback/link-local/RFC 6890 IP literals and `localhost` refused
  (`http.parse_ip` / `http.is_private`), unless `allow_private_ips`.
- Redirects are never followed: any 3xx is `RedirectBlocked`.
- Response bodies capped (`max_response_bytes`, default 64 KiB); error
  messages never echo URLs, tokens, header values, or response bodies.
  `redact_url` keeps only `scheme://host[:port]/<redacted>`.

**DNS-rebinding caveat:** URL validation inspects the literal host. A public
hostname that resolves to a private address is only stopped by the
`http.Client` transport's own dial-time checks (the pinned `http` package
resolves at dial time and applies its private-IP policy there; a dial-time
refusal is classified `SsrfBlocked`, not retried as transient). Pin/resolve
defensively in your transport layer if you accept untrusted hostnames.

**Policy forwarding caveat:** `TransportSecurityPolicy.allow_http` /
`allow_private_ips` loosen *this package's* URL validation only. They are
**not** passed to `http.Client.Live` (which is also IPv4-only): a sink
configured to allow private IPs still needs a transport layer that permits
them (for example a matching `http.Client.Reactor` / `ClientFetch`
provision), or the transport will refuse the dial regardless. Conversely,
the default fail-closed policy here does not harden a custom transport —
provide one with its own SSRF/dial-time checks if you accept untrusted
hostnames.

## Configuration JSON

`AlertsConfig.from_json(text)` decodes declaratively and rejects unknown
fields at every level; `AlertsConfig.build()` returns a ready `AlertRouter`.
Secrets decode into `std.Redacted<str>` and never appear in `Show` output.

```json
{
  "dedupe_window_secs": 60,
  "queue_capacity": 256,
  "max_retries": 2,
  "sinks": [
    {"type": "memory", "name": "audit", "min_severity": "warn", "categories": ["security"]},
    {"type": "slack", "url": "https://hooks.slack.com/services/T/B/…", "min_severity": "error"},
    {"type": "webhook", "url": "https://hooks.example.com/alerts", "signing_secret": "…",
     "headers": {"X-Team": "ops"}},
    {"type": "gotify", "base_url": "https://push.example.com", "token": "…"},
    {"type": "ntfy", "url": "https://ntfy.example.com/ops", "token": "…"},
    {"type": "twilio", "account_sid": "AC…", "token": "…", "from": "+1…", "to": ["+1…"]},
    {"type": "email", "from": "alerts@example.com", "to": ["ops@example.com"]}
  ]
}
```

Sink `type` values: `log`, `memory`, `webhook`, `slack`, `discord`, `teams`,
`gotify`, `ntfy`, `twilio`, `sms`, `email`. Optional per-sink `allow_http` /
`allow_private_ips` loosen the transport policy (trusted local relays only).

## Custom sinks

Implement the `AlertSink` service for single-sink lexical wiring, or add a
variant to the `Sink` enum + a `send_to` in its module for router-held sinks.
Return `Transient` only when resending the whole delivery is safe; set
`retry_on_timeout: false` when your protocol can accept before returning;
never put secrets in error messages.

## Testing

Everything is zero-socket: provide `http.Client.Stub` with routes, dispatch,
then inspect `http.ClientStubCtrl.requests()`. See
`src/notifications_tests.blood` for the full matrix (HMAC golden vectors,
SSRF/redirect refusal, redaction, dedupe eviction, `Retry-After` caps,
email-seam behavior, config rejection).

```sh
blood check lib/notifications/
blood test lib/notifications/
blood lint
```
