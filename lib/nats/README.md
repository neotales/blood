# neotales.nats

NATS core pub/sub and request-reply client with optional headers, queue groups, NKey auth, and a JetStream subset.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/nats --name neotales.nats
```

Provide `std.sys.Host` (Net, Clock, Random, Dns) at the root. For TLS 1.3, additionally provide a `tls.Tls` backend and use `NatsTlsClient.connect_tls` / `connect_tls_with_roots` (STARTTLS upgrade after the plaintext `INFO`); the plaintext `NatsClient.connect` fails closed on TLS configs. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Publish and receive a message.** ✨ A subscription timeout returns `.None` instead of failing.

```blood
let mut client = neotales.nats.NatsClient.connect(
    neotales.nats.NatsConfig.from_url("nats://127.0.0.1:4222")?)?
let sub = client.subscribe("greetings.>")?
client.flush()?
client.publish("greetings.world", std.bytes.of_str("hello"))?
match sub.next_message(mut client, 5000u64)? {
    .Some(msg) => assert msg.payload_text() == "hello",
    .None => assert false,
}
client.close()
```

**Request-reply in one call.** `request(subject, payload, timeout_ms)` generates an inbox subject, publishes, and waits for the reply.

**JetStream when you need durability.** `js_create_stream`, `js_publish` (returns a `PubAck`), `js_create_consumer`, and `js_fetch_next` cover the basic stream workflow.

## Licence

[MIT](../../LICENSE.md)
