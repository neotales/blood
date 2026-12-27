# neotales.notifications recipes

Examples use Blood 0.0.25 and the exported API of `neotales.notifications`. Dispatch needs `http.Client`, `std.Log`, and an `EmailTransport` at the root. Tests live in `src/notifications_tests.blood` and run entirely against the HTTP stub and in-memory transports.

## Wire the root for tests

```blood
namespace app

provide {
    http.Client.Stub(http.ClientStubConfig.empty())
    neotales.notifications.EmailTransport.None
    std.Log.Null
    std.sys.Clock.Fixed
    std.sys.Random.Fixed
} {
    // Dispatch work here.
}
```

## Build an event and dispatch it now

```blood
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

`AlertEvent.new(severity, category, title, summary)` needs `std.sys.Clock` and `std.sys.Random` (for the UUID) and fails `neotales.uuid.UuidError`. `AlertEvent.at(id, severity, category, title, summary, timestamp_unix)` builds a fully specified event without those needs. Builders: `with_source`, `with_dedupe_key`, `with_field(key, value)`, `with_timestamp`. Readers: `field(key)`, `format_plain_text()`, `format_sms_text()`, `to_json()`. Severity order: `Debug < Info < Warn < Error < Critical`, with `as_str()`, `parse(raw)` (accepts `warning` and `high` aliases), `badge()`, `gotify_priority()`, `ntfy_priority()`, `ntfy_tags()`, and `accent_rgb()`.

Dispatch synchronously with `dispatch_now(ev, now_unix)` or queue with `try_enqueue(ev)` and drain with `flush(now_unix)`; `shutdown(now_unix)` flushes and closes. Reports carry delivery counts (`report.is_clean()` checks a clean flush). Router builders: `with_rule(rule)`, `add_rule(rule)` (mutating form), `with_retry(max_retries, base_delay_ms, max_delay_ms)`, `with_retry_after_cap(secs)`, `with_attempt_budget_ms(budget_ms)`, `with_queue_capacity(capacity)`, `with_dedupe(config)`, `with_rng_seed(seed)`. `validate()` reports invalid combinations that the infallible builders accepted. Readers: `queue_len()`, `rule_count()`, `is_closed()`, `dedupe_stats(now_unix)`. `AlertRouter.new_seeded()` seeds from OS entropy (needs `std.sys.Random`). Close linear values with `defer AlertRouter.close(move router)` and `defer MemorySink.close(move probe)` so cleanup runs on `?` exits.

Dispatch retries are reported as waits in the report, not slept by the synchronous router. `DedupeConfig.new()` (enabled: 60 s window, 4096 entries), `disabled()`, `with_window_secs`, `with_max_entries`, `with_max_key_bytes`, `is_enabled()`, `validate()`.

## Rule on severity and category

```blood
let rule = neotales.notifications.SinkRule.new(.Memory(mem))
    .with_min_severity(.Warn)
    .with_category_prefix("security.")
assert rule.matches(ev)
```

## Load configuration from JSON

```blood
let cfg = neotales.notifications.AlertsConfig.from_json(r#"
{
  "dedupe_window_secs": 60,
  "sinks": [
    {"type": "slack", "url": "https://hooks.slack.com/services/redacted", "min_severity": "warn"},
    {"type": "webhook", "url": "https://example.com/hook", "signing_secret": "replace-me"}
  ]
}
"#)?
let router = cfg.build()?
defer neotales.notifications.AlertRouter.close(move router)
```

Unknown fields at any level are rejected (`NotificationError.InvalidConfig`), and malformed JSON never echoes the document because it carries secrets. Supported sink `type` values: `log`, `memory`, `webhook`, `slack`, `discord`, `teams`, `gotify`, `ntfy`, `twilio`, `sms`, `email`. Build from code instead with `AlertsConfig.new()`, or with individual `SinkConfig.new(kind)` values carrying fields such as `url`, `base_url`, `signing_secret`, `token`, `username`, `password`, `channel`, `account_sid`, `from`, `to`, `headers`, `allow_http`, and `allow_private_ips`. Secret-bearing fields are `std.Redacted<str>` and never appear in `Show` output.

## Configure an HTTP sink

Webhook with HMAC signing:

```blood
let sink = neotales.notifications.WebhookSink.new(
    neotales.notifications.WebhookConfig.new("https://hooks.example.com/alerts")
        .with_signing_secret("shh"))?
```

`sign_hmac_sha256(secret, body)` produces the `sha256=<hex>` tag and fails for an empty secret. Signature headers: `HEADER_SIGNATURE_256` (`X-Signature-256`), `HEADER_SIGNATURE_256_TIMESTAMPED`, `HEADER_WEBHOOK_TIMESTAMP`, `HEADER_WEBHOOK_ID`. The constructor rejects reserved signature headers in `with_header(name, value)` and refuses private-IP URLs under the default policy.

Slack, Discord, and Teams webhooks follow the same shape:

```blood
let slack = neotales.notifications.SlackSink.new(
    neotales.notifications.SlackConfig.new("https://hooks.slack.com/services/redacted")
        .with_channel("#ops")
        .with_username("alerts"))?
let discord = neotales.notifications.DiscordSink.new(
    neotales.notifications.DiscordConfig.new("https://discord.com/api/webhooks/1/redacted"))?
let teams = neotales.notifications.TeamsSink.new(
    neotales.notifications.TeamsConfig.new("https://example.webhook.office.com/redacted"))?
let payload = neotales.notifications.build_slack_payload(ev, .Some("#ops"), .None)
```

Push sinks:

```blood
let gotify = neotales.notifications.GotifySink.new(
    neotales.notifications.GotifyConfig.new("https://push.example.com", "app-token"))?
let ntfy = neotales.notifications.NtfySink.new(
    neotales.notifications.NtfyConfig.new("https://ntfy.example.com/ops")
        .with_bearer_token("tk"))?
let ntfy_basic = neotales.notifications.NtfySink.new(
    neotales.notifications.NtfyConfig.new("https://ntfy.example.com/ops")
        .with_basic_auth("user", "pass"))?
```

SMS sinks:

```blood
let twilio_cfg = neotales.notifications.TwilioConfig.new("AC123", "token", "+15550001111", ["+15551234567"])
let twilio = neotales.notifications.TwilioSmsSink.new(move twilio_cfg)?
let sms_cfg = neotales.notifications.GenericSmsConfig.new("https://sms.example.com/send", "ALERTS", ["+15551234567"])
let sms = neotales.notifications.GenericSmsSink.new(move sms_cfg)?
```

Every sink config accepts `with_name(name)` and `with_policy(TransportSecurityPolicy)`. Send directly with `sink.send_to(ev)` (needs `http.Client` for HTTP sinks) or wrap the sink in `SinkRule.new(.Slack(slack))` style enum variants: `Sink.Log`, `.Memory`, `.Webhook`, `.Slack`, `.Discord`, `.Teams`, `.Gotify`, `.Ntfy`, `.Twilio`, `.GenericSms`, `.Email`, read back with `Sink.name(s)` and `Sink.capabilities(s)`.

## Send email through the transport seam

```blood
let transport = neotales.notifications.MemoryEmailTransport.new()
let probe = transport.shared()
defer neotales.notifications.MemoryEmailTransport.close(move probe)
let sink = neotales.notifications.EmailSink.new(
    neotales.notifications.EmailConfig.new("alerts@example.com", ["ops@example.com"]))?
let message = sink.render(ev)
sink.send_to(ev)?
assert probe.len() == 1u64
```

Provide the transport at the root with `MemoryEmailTransport.Alert(transport)` or `LogEmailTransport.Alert(LogEmailTransport.new("mail"))` layers. `EmailTransport.None` (the default) makes email sends fail, which keeps tests without a mail transport honest. `email_retry_on_timeout()` reports the active transport policy; `EmailSink.retry_on_timeout()` and `EmailSink.capabilities()` expose the sink view. `MemoryEmailTransport.messages()`, `clear()`, and `len()` inspect captured mail.

## Tighten or relax transport security

The default `TransportSecurityPolicy` is fail-closed: HTTPS only, no private, loopback, or RFC 6890 destinations, redirects never followed (a 3xx response is `RedirectBlocked`), and a 64 KiB response cap (`DEFAULT_MAX_RESPONSE_BYTES`), with `Retry-After` hints capped at 120 s (`DEFAULT_MAX_RETRY_AFTER_SECS`).

```blood
let local_policy = neotales.notifications.TransportSecurityPolicy.new()
    .with_allow_http(true)
    .with_allow_private_ips(true)
    .with_timeout_ms(5000u64)
    .with_max_response_bytes(65536u64)
let sink = neotales.notifications.WebhookSink.new(
    neotales.notifications.WebhookConfig.new("http://127.0.0.1:8080/hook").with_policy(local_policy))?
```

Relaxing the policy is for trusted local relays in tests. Helpers: `validate_url(url, field_name, policy)`, `apply_policy(req, policy)`, `execute_request(sink_name, req, policy)`, `check_response(sink_name, resp, policy)`, `cap_retry_after(policy, secs)`, `is_retryable_status(status)`, `map_client_error(sink_name, err)`, `redact_url(url)`, `request_header(req, sink_name, name, value)`, `request_bearer(req, sink_name, token)`, and `base64_encode(bytes)`.

Errors: `NotificationError.InvalidConfig`, `.SsrfBlocked`, `.RedirectBlocked`, `.Transient { message, status, retry_after_secs }`, `.Permanent`, `.Uncertain`, `.QueueFull`, `.Closed`, `.Timeout`, classified with `is_retryable()`, `status()`, `retry_after_secs()`, and `describe()`. Constructors: `invalid_config(message)`, `transient(message)`, `permanent(message)`.

## Single-sink wiring without a router

Bind one sink as the `AlertSink` service (`SlackSink.Alert(sink)`, `DiscordSink.Alert(sink)`, `TeamsSink.Alert(sink)`, `GotifySink.Alert(sink)`, `NtfySink.Alert(sink)`, `WebhookSink.Alert(sink)`, `EmailSink.Alert(sink)` layers each need `http.Client` or `EmailTransport` as listed in source) and call `send_alert(event)`. `MemorySink.standard()` and `LogSink.standard()` build the default-named inspection and logging sinks; `LogSink.new(name).send_to(ev)` writes one structured log line (needs `std.Log`). `MemorySink.events()`, `take_events()`, `clear()`, `is_empty()`, and `with_max_events(n)` inspect captured events.
