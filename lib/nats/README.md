# neotales.nats

Connects to NATS for core pub/sub and request-reply messaging.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/nats --name neotales.nats
```

## What you can do

**Publish and receive a message.** A subscription timeout returns `None`. ✨

```blood
let mut client = NatsClient.connect(
    NatsConfig.from_url("nats://127.0.0.1:4222")?)?
let sub = client.subscribe("greetings.>")?
client.flush()?
client.publish("greetings.world", std.bytes.of_str("hello"))?
match sub.next_message(mut client, 5000u64)? {
    .Some(msg) => assert msg.payload_text() == "hello",
    .None => assert false,
}
client.close()
```

Provide `std.sys.Host` for network I/O. TLS configurations fail closed because this package has no TLS transport.

## Licence

[MIT](../../LICENSE.md)
