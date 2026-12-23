# neotales.nats

A Blood client for [NATS](https://nats.io) core pub/sub, request-reply,
`NATS/1.0` headers, and JetStream (`$JS.API.*`), over a plain
`std.sys.Net` TCP socket. The package has two layers:

- **`wire.blood`** — a pure-Blood, sans-I/O codec: subject and queue
  validation, the `NATS/1.0` header block, `INFO`/`CONNECT` JSON, an
  incremental server-frame parser (`parse_server_frame` returns `.None`
  until a frame is complete), and the client frame encoders
  (`encode_pub`, `encode_hpub`, `encode_sub`, `encode_unsub`,
  `encode_ping`, `encode_pong`, `encode_connect`).
- **`client.blood` / `jetstream.blood`** — a live client on top of the
  codec. Incoming `MSG`/`HMSG` frames are buffered per subscription
  id inside the client, so several subscriptions (plus request inboxes)
  can share one connection, and `next_message`/`request`/`flush` honor
  their timeouts via a non-blocking socket and a monotonic deadline.

## Configuration

```blood
let cfg = NatsConfig.new()
    .with_host("127.0.0.1")          // default "localhost"
    .with_port(4222u16)              // default 4222
    .with_name("my-service")         // sent as CONNECT name
    .with_connect_timeout_ms(10000u64)
    .with_request_timeout_ms(10000u64)

// or from a URL: nats://[user[:pass]@]host[:port], tls://...
let cfg = NatsConfig.from_url("nats://alice:secret@nats.internal:4222")?
```

Authentication is one of `NatsAuth.None`, `.Token { token }`,
`.UserPass { user, pass }`, or `.NKey { seed }`
(`with_token` / `with_user_pass` / `with_nkey_seed` / `with_auth`).
For NKey auth, the seed is decoded (base32 + CRC16-XMODEM), the public
key is derived with `std.crypto.ed25519_public`, and the server's INFO
nonce is signed (`sign_nkey_nonce` returns the public key and a
base64url-no-pad Ed25519 signature).

**Redaction guarantee:** `NatsConfig.describe()` and
`NatsUrl.describe()` never contain a token, password, username, or
NKey seed — each secret is replaced with `"[REDACTED]"`. No error
message in this package echoes credentials either; server `-ERR` text
is reduced to a fixed sanitized summary (`Auth` vs `Server`), and URL
parse failures are generic.

## TLS: fail-closed

`NatsConfig.with_tls(true)` (or a `tls://` URL) makes
`NatsClient.connect` fail immediately with `NatsError.Tls`. The same
happens if the server's INFO requires TLS (`tls_required`) while the
config is plaintext. This package has no TLS termination wired to
Blood's TLS layer yet, so it **never silently downgrades** a TLS
config to plaintext — fix the config or wait for TLS support.

## Examples

All I/O roots need `std.sys.Host` (and
`std.sys.Clock`/`std.sys.Random` where shown). These snippets assume
`provide { std.sys.Host } { ... }`.

### Connect + pub/sub

```blood
let client = NatsClient.connect(NatsConfig.from_url("nats://127.0.0.1:4222")?)?
let sub = client.subscribe("greetings.>")?
client.flush()?                                   // PING/PONG round-trip
client.publish("greetings.world", std.bytes.of_str("hello"))?  // payload: [u8]
match sub.next_message(mut client, 5000u64)? {
    .Some(msg) => assert msg.payload_text() == "hello",
    .None => assert false,                        // timed out
}
sub.unsubscribe(mut client, .None)?
client.close()
```

Methods take the client mutably (`mut client` at call sites, or the dot
receiver). `next_message` returns `.None` on timeout (it does not
fail). Multiple subscriptions on one client are safe: messages are
dispatched by `sid`.

Queue groups deliver each message to exactly one member:

```blood
let worker = client.subscribe_queue("jobs", "workers")?
```

Headers (`HPUB`/`HMSG`) and explicit unsubscribe limits:

```blood
client.publish_with_headers("jobs", [("Trace-Id", "abc")], payload)?
sub.unsubscribe(mut client, .Some(1u64))?   // stop after 1 more message
```

### Request-reply

```blood
// On a responder connection:
let sub = client.subscribe("svc.echo")?
match sub.next_message(mut client, 60000u64)? {
    .Some(msg) => match msg.reply_to.clone() {
        .Some(reply) => client.publish(reply, msg.payload.clone())?,
        .None => (),
    },
    .None => (),
}

// On the requester:
let reply = client.request("svc.echo", payload, 5000u64)?
let reply = client.request_with_headers("svc.echo", [("X-Req", "1")], payload, 5000u64)?
```

Requests use a fresh `_INBOX.<random>` subscription, cleaned up with
`UNSUB <sid> 1`. A `503 No Responders` status fails with
`NatsError.NotFound`; expiry fails with `NatsError.Timeout`.

### JetStream

```blood
let stream = js_create_stream(mut client,
    StreamConfig.new("ORDERS").with_subjects(["orders.>"]).with_storage("memory"),
    10000u64)?
let ack = js_publish(mut client, "orders.created", payload, 10000u64)?
assert ack.seq == 1u64 && !ack.duplicate
let info = js_stream_info(mut client, "ORDERS", 10000u64)?
assert info.messages == 1u64

let consumer = js_create_consumer(mut client, "ORDERS",
    ConsumerConfig.new("worker1").with_filter_subject("orders.created"),
    10000u64)?
let batch = js_fetch_next(mut client, "ORDERS", "worker1", 10u64, 3000u64)?
assert js_delete_stream(mut client, "ORDERS", 10000u64)?
```

`js_create_consumer` sends the current `$JS.API` wrapper shape
(`{"stream_name": …, "config": {…}}`) to
`$JS.API.CONSUMER.CREATE.<stream>.<durable>`. Stream/consumer names
must be single tokens (no `.`, `*`, `>`, whitespace, or control
characters). API `error` replies map to `NatsError.NotFound` (404 /
stream- or consumer-not-found) or `NatsError.Server` with a sanitized
description.

## Errors

`NatsError` is an `@derive(Eq)` enum: `InvalidConfig`, `Connection`,
`Tls`, `Auth`, `Timeout`, `Protocol`, `Server`, `Limit`, `Closed`,
`NotFound` — each carrying a secret-free `{ message }`.
`NatsError.describe(err)` renders a one-line summary and
`NatsError.kind(err)` returns the stable tag (`"invalid_config"`,
`"connection"`, `"tls"`, `"auth"`, `"timeout"`, `"protocol"`,
`"server"`, `"limit"`, `"closed"`, `"not_found"`).

## Tests

- `src/nats_tests.blood` — unit tests: URL/config validation and
  redaction, subject validation, wire round-trips (including partial
  frames and the 503 header status), NKey encode/decode + nonce
  signing/verification, and JetStream JSON codecs.
- `src/nats_live_tests.blood` — live tests against a `nats:2-alpine`
  container (`test_containers_lite`, `-js` enabled): connect/flush,
  pub/sub, headers, queue groups, unsubscribe `max`, request-reply,
  and the full JetStream create/publish/ack/info/consumer/fetch/delete
  flow. Gated on Docker availability; containers are always stopped
  with `defer container.stop()`.

Run everything with `blood test lib/nats`, then `blood check` and
`blood lint`.
