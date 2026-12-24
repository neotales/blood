# neotales.notifications — agent guide

Blood package `neotales.notifications` (`lib/notifications/`). Read
`README.md` first. This file is the copy-pasteable coding guide.

## Layout

```text
package.blood                 deps: http, log (.Blood), neotales.retry,
                              neotales.resilience, neotales.uuid
src/error.blood               NotificationError (9 variants, redacted msgs)
src/event.blood               Severity, AlertEvent, json_quote, truncate_bytes
src/security.blood            TransportSecurityPolicy, validate_url,
                              redact_url, check_response, execute_request
src/sink.blood                SinkCapabilities, AlertSink service, LogSink,
                              MemorySink, Sink enum + dispatch
src/router.blood              SinkRule, DedupeConfig, AlertRouter (queue,
                              dedupe, retries, flush/shutdown), DispatchReport
src/config.blood              AlertsConfig/SinkConfig JSON decode + build()
src/sinks/webhook.blood       WebhookSink + HMAC-SHA256 signing/verify
src/sinks/slack.blood         SlackSink (escaped Block Kit)
src/sinks/discord.blood       DiscordSink (Embeds) + iso8601_utc
src/sinks/teams.blood         TeamsSink (Adaptive Card 1.4)
src/sinks/gotify.blood        GotifySink (X-Gotify-Key, /message)
src/sinks/ntfy.blood          NtfySink (RFC-2047 title, Bearer/Basic)
src/sinks/sms.blood           TwilioSmsSink, GenericSmsSink, form_encode
src/sinks/email.blood         EmailMessage, EmailTransport service, EmailSink
src/notifications_tests.blood zero-socket conformance tests (45)
```

## Key signatures

```blood
AlertEvent.new(sev, category, title, summary) -> AlertEvent
    needs { std.sys.Clock, std.sys.Random } fails { neotales.uuid.UuidError }
AlertEvent.at(id, sev, category, title, summary, timestamp_unix) -> AlertEvent  // deterministic
SinkRule.new(move sink).with_min_severity(s).with_category_prefix(p)             // dot-prefix match
AlertRouter.new().with_rule(move rule).with_dedupe(cfg).with_queue_capacity(n)
    .with_retry(max_retries, base_ms, max_ms).with_retry_after_cap(secs)
AlertRouter.new_seeded() needs { std.sys.Random } fails { std.sys.IoError, std.os.Errno }
    // OS-entropy SipHash key + jitter seed; AlertRouter.new() is the
    // effect-free pure counterpart (validates via validate()/dispatch_now)
router.dispatch_now(ev, now_unix) -> DispatchReport fails { NotificationError }
    needs { http.Client, std.Log, EmailTransport }
router.try_enqueue(ev) / router.flush(now_unix) / router.shutdown(now_unix)
validate_url(url, field_name, policy) fails { NotificationError }   // SsrfBlocked / InvalidConfig
redact_url(url) -> str                                              // scheme://host[:port]/<redacted>
AlertsConfig.from_json(text) -> AlertsConfig fails { NotificationError }  // unknown fields rejected
cfg.build() -> AlertRouter fails { NotificationError }
Sink.send_to(sink, ev) needs { http.Client, std.Log, EmailTransport }
send_alert(ev) needs { AlertSink }                                  // single-sink service seam
```

## Invariants (do not break)

- **Never echo secrets.** Error messages are built from sink names, field
  labels, and status codes only — never URLs (webhook paths *are* the token),
  header values, tokens, or response bodies. New error sites must go through
  `redact_url` / generic messages. Ownership: `Redacted.expose()` returns a
  *view* whose `.clone()` stays borrowed — materialise owned copies with
  `redacted_string(r)` (in `security.blood`).
- **Email never retries on timeout.** `EmailSink.capabilities()` and every
  `EmailTransport` layer return `retry_on_timeout: false`. The router turns
  such timeouts into `Uncertain`. Same rule for multi-recipient SMS.
- **Redirects are refused, not followed.** 3xx ⇒ `RedirectBlocked`.
- **Policy relaxation is local.** `allow_http`/`allow_private_ips`
  loosen only this package's `validate_url`; they are not forwarded
  to `http.Client.Live` (IPv4-only). Callers needing private-IP
  dials must provide a matching `http.Client.Reactor`/`ClientFetch`.
  Dial-time private-address refusals map to `SsrfBlocked`.
- **Dedupe records after delivery.** Entries are written only on
  success/`Uncertain` (never on total failure) and keyed per
  severity, so failures never suppress retries and higher-severity
  escalations bypass lower-severity entries. Router arithmetic
  saturates — invalid caps fail `InvalidConfig` in
  `validate()`/`dispatch_now`/`AlertsConfig.build()`, never trap.
- **Never latch a seed.** No `latch_process_seed` with a hardcoded
  literal (it poisons the runtime root) and no hardcoded PRNG seed:
  pure paths derive from `next_unique_id`; `new_seeded()` uses OS
  entropy. `DedupeConfig.validate()` checks bounds unconditionally.
- **Linear values:** `AlertRouter`, `MemorySink`, `MemoryEmailTransport` are
  linear (shared stores). Consume with `close(move x)` or
  `defer X.close(move x)` immediately after creation in tests/scopes —
  including on `?` exit paths. Probes from `MemorySink.shared()` are separate
  linear handles.
- **Move conventions are compiler-checked:** sink constructors take
  `move config`; `execute_request` takes `move req`; service calls
  (`AlertSink.send`, `EmailTransport.send`) and `http.Client.execute` take
  views — pass values bare.
- **UTF-8:** never slice `s[i..i+1]` per byte. Use `std.text.decode_char`
  loops (see `json_quote`, `escape_slack_mrkdwn`, `encode_ntfy_title`) or
  `floor_char_boundary` (`truncate_bytes`).

## Wiring a root

Dispatch needs three services provided (defaults exist for two):

```blood
provide {
    http.Client.Stub(move stub_cfg)   // tests; production: your http.Client layer
    neotales.notifications.EmailTransport.None        // or Memory/Log/custom layer
    std.Log.Null                                      // or a `log` package layer
} { ... }
```

Inside tests, `provide` them explicitly — service defaults do not apply
implicitly there.

## Anti-patterns

- No `http.Client.execute` without `validate_url` first (sinks re-validate at
  send time; keep it).
- No storing closures in structs/`Vec`s (second-class in Blood) — the `Sink`
  enum + match dispatch is the multi-sink mechanism.
- No `let mut` (removed), no bare `Some(x)`/`Ok(x)`, no `::`, no `as` casts,
  no string interpolation of `$schema`-like literals (write `$$schema`).
- No sleeping in the router: waits are recorded in `DispatchReport.waits_ms`.
- No PII in `AlertEvent.fields` — callers pass pre-redacted values.

## Verification

```sh
blood check lib/notifications/
blood test lib/notifications/
blood lint
```

All tests are zero-socket (`http.Client.Stub`, `Clock.Fixed`,
`Random.Fixed`). If a test needs a new stub route, prefer
`stub_post(path, status)` / `StubRoute.ok` with explicit `ClientHeaders`
(for `Retry-After`) in `notifications_tests.blood`.
