# neotales.notifications reference

Package `neotales.notifications` routes `AlertEvent` values through `AlertRouter` rules to `Sink` values. HTTP sinks use the `http` package client; email uses the `EmailTransport` service seam. Retry waits are computed and reported, never slept by the router.

## Events and severity

`AlertEvent.new(severity, category, title, summary)` (needs Clock and Random, fails `UuidError`), `AlertEvent.at(id, severity, category, title, summary, timestamp_unix)`, builders `with_source`, `with_dedupe_key`, `with_field`, `with_timestamp`; readers/builders `field(key)`, `format_plain_text()`, `format_sms_text()`, `to_json()`. `Severity.Debug`, `.Info`, `.Warn`, `.Error`, `.Critical` (ordered, `Hash` and `Ord`), with `as_str()`, `parse(raw)`, `badge()`, `accent_rgb()`, `gotify_priority()`, `ntfy_priority()`, `ntfy_tags()`. Helpers: `json_quote(s)`, `hex_encode(bytes)`, `lower_ascii(s)`, `truncate_bytes(s, max_bytes)`.

## Router

`AlertRouter.new()`, `new_seeded()` (needs Random), builders `with_rule`, `with_retry(max_retries, base_delay_ms, max_delay_ms)`, `with_retry_after_cap(secs)`, `with_attempt_budget_ms(ms)`, `with_queue_capacity(capacity)`, `with_dedupe(config)`, `with_rng_seed(seed)`; mutating `add_rule(rule)`. Operations: `dispatch_now(ev, now_unix)`, `try_enqueue(ev)`, `flush(now_unix)`, `shutdown(now_unix)`, `validate()`, `close()`, `is_closed()`, `queue_len()`, `rule_count()`, `dedupe_stats(now_unix)`. `DispatchReport.new()`, `is_clean()`, with delivered, retried, deduped, and failed counters. `SinkRule.new(sink)`, `with_min_severity`, `with_category_prefix`, `matches(ev)`. `DedupeConfig.new()`, `disabled()`, `with_window_secs`, `with_max_entries`, `with_max_key_bytes`, `is_enabled()`, `validate()`. Limits: `MAX_ROUTER_RETRIES` (100), `MAX_RETRY_AFTER_CAP_SECS`.

## Sinks

`Sink` variants: `Log(LogSink)`, `Memory(MemorySink)`, `Webhook(WebhookSink)`, `Slack(SlackSink)`, `Discord(DiscordSink)`, `Teams(TeamsSink)`, `Gotify(GotifySink)`, `Ntfy(NtfySink)`, `Twilio(TwilioSmsSink)`, `GenericSms(GenericSmsSink)`, `Email(EmailSink)`, with `name(s)`, `capabilities(s)`, `send_to(s, ev)`, `close(s)`. `SinkCapabilities.standard()`. `send_alert(event)` dispatches through the bound `AlertSink` service (default `AlertSink.None`).

Per-sink constructors: `LogSink.new(name)`, `standard()`; `MemorySink.new(name)`, `standard()`, `shared(s)`, `with_max_events(s, n)`, `events(s)`, `take_events(s)`, `clear(s)`, `len(s)`, `is_empty(s)`, `close(s)`; `WebhookSink.new(WebhookConfig.new(url).with_signing_secret(secret).with_header(name, value))`; `SlackSink.new(SlackConfig.new(webhook_url).with_channel(c).with_username(u))`; `DiscordSink.new(DiscordConfig.new(webhook_url).with_username(u))`; `TeamsSink.new(TeamsConfig.new(webhook_url))`; `GotifySink.new(GotifyConfig.new(base_url, app_token))`; `NtfySink.new(NtfyConfig.new(topic_url).with_bearer_token(t).with_basic_auth(u, p))` with `NtfyAuth.bearer(token)` / `NtfyAuth.basic(username, password)`; `TwilioSmsSink.new(TwilioConfig.new(account_sid, auth_token, from, to))`; `GenericSmsSink.new(GenericSmsConfig.new(endpoint_url, from, to))`; `EmailSink.new(EmailConfig.new(from, to))` with `render(s, ev)`, `retry_on_timeout(s)`, `capabilities(s)`. All configs accept `with_name(name)`; HTTP sink configs also accept `with_policy(policy)`. Payload builders: `build_slack_payload(ev, channel, username)`, `build_discord_payload(ev, username)`, `build_gotify_payload(ev)`, `iso8601_utc(unix_secs)`, `encode_ntfy_title(raw)`, `form_encode(s)`, `sign_hmac_sha256(secret, body)`.

Email seam: `EmailTransport` service (default `EmailTransport.None`), `MemoryEmailTransport.new()`, `shared(t)`, `messages(t)`, `clear(t)`, `len(t)`, `close(t)`, `send_to(t, message)`; `LogEmailTransport.new(name)`, `send_to(t, message)`; `email_retry_on_timeout()`.

Configuration: `AlertsConfig.new()`, `from_json(text)`, `build()`; `SinkConfig.new(kind)`; `SinkRuleConfig`. Sink kinds: `log`, `memory`, `webhook`, `slack`, `discord`, `teams`, `gotify`, `ntfy`, `twilio`, `sms`, `email`.

Security: `TransportSecurityPolicy.new()` with `with_allow_http`, `with_allow_private_ips`, `with_timeout_ms`, `with_max_response_bytes`; defaults `DEFAULT_MAX_RESPONSE_BYTES` (65536) and `DEFAULT_MAX_RETRY_AFTER_SECS` (120). Errors: `NotificationError` variants `InvalidConfig`, `SsrfBlocked`, `RedirectBlocked`, `Transient`, `Permanent`, `Uncertain`, `QueueFull`, `Closed`, `Timeout` with `describe()`, `is_retryable()`, `status()`, `retry_after_secs()`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Webhook (HMAC-signed), Slack, Discord, Teams, Gotify, ntfy sinks | Other chat providers (Telegram, Mattermost, and similar) |
| Twilio SMS and generic HTTP SMS gateway | SMS providers beyond Twilio and the generic gateway shape |
| Email through the `EmailTransport` seam (memory and log transports ship; production SMTP is the embedder transport) | Built-in SMTP client |
| Severity and category-prefix rules, dedupe windows, bounded queue, retry reporting with `Retry-After` caps | Persisted queues across restarts |
| JSON config (`AlertsConfig.from_json`) and code-built config | YAML or TOML config decoding |
| Fail-closed transport policy: HTTPS only, SSRF guards, no redirects, capped responses | HTTP/2 or connection pooling controls (the `http` client owns transport) |
| Redacted secrets in `Show` output, URLs, and errors | Alert aggregation, grouping, or inhibition rules |
