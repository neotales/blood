# neotales.amqp

Encodes AMQP 0-9-1 frames and connects to brokers over TCP.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/amqp --name neotales.amqp
```

## What you can do

**Parse a broker URL.** Passwords stay redacted in descriptions. 🔒

```blood
let cfg = AmqpConfig.from_url("amqp://alice:secret@127.0.0.1:5672/myhost")?
assert cfg.describe() == "amqp://alice@127.0.0.1:5672/myhost (password redacted)"
```

**Encode a frame.** `try_decode_frame` returns `.None` when it needs more bytes.

```blood
let frame = AmqpFrame.new(FRAME_METHOD, 1u16, encode_basic_publish("ex", "rk", BasicPublishOptions { mandatory: true, immediate: false })?)
let bytes = frame.encode()?
match try_decode_frame(bytes.clone(), 0u32)? {
    .Some(pair) => assert pair.0.frame_type == 1u8,
    .None => (),
}
```

**Connect and publish.** Hosts must be IP literals. TLS URLs fail closed because TLS is not implemented.

```blood
let cfg = AmqpConfig.from_url("amqp://guest:guest@127.0.0.1:5672/")?
let conn = AmqpConnection.connect(cfg)?
defer conn.release()
let ch = conn.open_channel()?
defer ch.release()
ch.basic_publish("blood.ex", "rk", BasicPublishOptions.new(), BasicProperties.new(), std.bytes.of_str("hello"))?
```

## Licence

[MIT](../../LICENSE.md)
