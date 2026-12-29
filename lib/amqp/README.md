# neotales.amqp

AMQP 0-9-1 client: encodes frames over TCP, declares exchanges and queues, publishes, consumes, and confirms.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/amqp --name neotales.amqp
```

Hosts must be IP literals when dialing. For `amqps://`, additionally provide a `tls.Tls` backend and use `AmqpTlsConnection.connect_tls` / `connect_tls_with_roots` (direct TLS 1.3 over TCP before the AMQP header); the plaintext `AmqpConnection.connect` fails closed on TLS configs. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Parse a broker URL.** 🔒 Passwords stay redacted in descriptions and errors.

```blood
let cfg = neotales.amqp.AmqpConfig.from_url("amqp://alice:secret@127.0.0.1:5672/myhost")?
assert cfg.describe() == "amqp://alice@127.0.0.1:5672/myhost (password redacted)"
```

**Declare, bind, publish.** 🐇 The channel API mirrors the AMQP methods.

```blood
let conn = neotales.amqp.AmqpConnection.connect(cfg)?
defer conn.release()
let ch = conn.open_channel()?
defer ch.release()
ch.exchange_declare("blood.ex", "direct", neotales.amqp.ExchangeDeclareOptions.new())?
let declared = ch.queue_declare("blood.q", neotales.amqp.QueueDeclareOptions.new().with_durable(true))?
ch.queue_bind("blood.q", "blood.ex", "rk1", [])?
ch.basic_publish("blood.ex", "rk1", neotales.amqp.BasicPublishOptions.new(), neotales.amqp.BasicProperties.new(), std.bytes.of_str("hello"))?
```

**Encode frames without a broker.** `encode_basic_publish` builds a method payload and `try_decode_frame` returns `.None` when it needs more bytes, so buffered parsers can wait for the rest of a frame.

## Licence

[MIT](../../LICENSE.md)
