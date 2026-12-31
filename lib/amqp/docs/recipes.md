# neotales.amqp recipes

Examples use Blood 0.0.29 and the exported API of `neotales.amqp`. Live examples mirror `src/amqp_live_tests.blood` (package namespace there, so names are qualified here).

## Parse a URL and tune the config

```blood
let cfg = neotales.amqp.AmqpConfig.from_url("amqp://alice:secret@127.0.0.1:5672/myhost")?
assert cfg.describe() == "amqp://alice@127.0.0.1:5672/myhost (password redacted)"
```

Defaults from `AmqpConfig.new()`: host `127.0.0.1`, port 5672, user and password `guest`, vhost `/`, heartbeat 60, frame_max 131072, connect timeout 10000 ms, command timeout 30000 ms. Query overrides work in URLs: `?heartbeat=30&frame_max=8192&channel_max=7`. Percent escapes decode in user, password, and vhost (`u%3Aser` becomes `u:ser`); malformed escapes fail `AmqpError.InvalidConfig`. IPv6 literals parse with brackets (`amqp://bob@[::1]:5679/vh`).

```blood
let tuned = neotales.amqp.AmqpConfig.new()
    .with_host("127.0.0.1")
    .with_port(9999u16)
    .with_vhost("vh")
    .with_username("bob")
    .with_heartbeat(10u16)
    .with_frame_max(8192u32)
    .with_channel_max(100u16)
    .with_connect_timeout_ms(5000u64)
    .with_command_timeout_ms(30000u64)
tuned.validate()?
let parsed = neotales.amqp.AmqpUrl.parse("amqp://db.internal")?
assert parsed.port == 5672u16
assert parsed.vhost == "/"
let tls_url = neotales.amqp.AmqpUrl.parse("amqps://broker.example")?
assert tls_url.use_tls
assert tls_url.port == 5671u16
let from_parsed = parsed.config()
```

An empty password describes as `(no password)`. `with_tls(true)` marks the config TLS; such configs validate but fail closed at connect time (see the reference).

## Connect, declare, bind and publish

Hosts must be IP literals when dialing (`std.sys.Net` connects by address), so use `127.0.0.1` in this recipe.

```blood
let cfg = neotales.amqp.AmqpConfig.from_url("amqp://guest:guest@127.0.0.1:5672/")?
let conn = neotales.amqp.AmqpConnection.connect(cfg)?
defer conn.release()
let ch = conn.open_channel()?
defer ch.release()
ch.exchange_declare("blood.ex", "direct", neotales.amqp.ExchangeDeclareOptions.new())?
let declared = ch.queue_declare("blood.q", neotales.amqp.QueueDeclareOptions.new().with_durable(true))?
ch.queue_bind("blood.q", "blood.ex", "rk1", [])?
let props = neotales.amqp.BasicProperties.new()
    .with_content_type("text/plain")
    .with_message_id("msg-1")
ch.basic_publish("blood.ex", "rk1", neotales.amqp.BasicPublishOptions.new(), props, std.bytes.of_str("hello amqp"))?
```

`BasicProperties` builders: `with_content_type`, `with_content_encoding`, `with_headers`, `with_delivery_mode(value: u8)`, `with_priority(value: u8)`, `with_correlation_id`, `with_reply_to`, `with_expiration`, `with_message_id`, `with_timestamp`, `with_message_type` (also read back with `message_type()`), `with_user_id`, `with_app_id`, `with_cluster_id`, and `with_kind`. `BasicPublishOptions.new().with_mandatory(true).with_immediate(false)` sets reliability flags. Connection readers: `conn.heartbeat()`, `conn.frame_max()`, `conn.channel_max()`, `conn.is_closed()`, `conn.config()`.

Settle a mandatory publish by draining returns with `ch.take_returns()` after an unroutable publish.

## Consume and acknowledge

```blood
let tag = ch.basic_consume("blood.q", "ctag-1", neotales.amqp.ConsumeOptions.new())?
match ch.next_delivery(5000u64)? {
    .Some(delivery) => {
        assert std.text.from_utf8_lossy(delivery.content.clone()) == "hello amqp"
        assert delivery.exchange == "blood.ex"
        assert delivery.routing_key == "rk1"
        ch.basic_ack(delivery.delivery_tag, false)?
    }
    .None => assert false,
}
ch.basic_cancel(tag)?
```

`AmqpDelivery` fields: `consumer_tag` (`Option<str>`), `delivery_tag`, `redelivered`, `exchange`, `routing_key`, `message_count` (`Option<u32>`), `properties` (`BasicProperties`), and `content` (`Vec<u8>`). `ConsumeOptions.new().with_no_ack(true).with_exclusive(true).with_no_local(false).with_prefetch_count(10u16)` tunes delivery. Pull one message without a consumer with `ch.basic_get("blood.q", false)` (`Option<AmqpDelivery>`). Reject or negatively acknowledge with `ch.basic_reject(delivery_tag, requeue)` and `ch.basic_nack(delivery_tag, neotales.amqp.BasicNackOptions.new().with_requeue(true).with_multiple(false))`. Flow control: `ch.basic_qos(prefetch_size, prefetch_count, global)`.

## Publisher confirms

```blood
ch.confirm_select()?
assert ch.confirm_mode()
ch.basic_publish("blood.ex", "rk1", neotales.amqp.BasicPublishOptions.new(), neotales.amqp.BasicProperties.new(), std.bytes.of_str("confirmed"))?
assert ch.wait_for_confirm(1000u64)?
```

## Queue and exchange administration

```blood
ch.queue_purge("blood.q", false)?
let deleted = ch.queue_delete("blood.q", neotales.amqp.QueueDeleteOptions.new())?
ch.queue_unbind("blood.q", "blood.ex", "rk1", neotales.amqp.QueueUnbindOptions.new())?
ch.exchange_delete("blood.ex", neotales.amqp.ExchangeDeleteOptions.new().with_if_unused(true))?
ch.close()
```

Options: `QueueDeclareOptions.with_exclusive`, `with_arguments`; `QueueDeleteOptions.with_if_unused`, `with_if_empty`, `with_nowait`; `ExchangeDeclareOptions.with_durable`, `with_arguments`; `ExchangeDeleteOptions.with_if_unused`, `with_nowait`. Close the connection with `conn.close()` (or release it with the `defer conn.release()` pattern above); `ch.is_closed()` and `conn.is_closed()` report state.

## Encode and decode frames

```blood
let payload = neotales.amqp.encode_basic_publish(
    "ex", "rk",
    neotales.amqp.BasicPublishOptions.new().with_mandatory(true))?
let frame = neotales.amqp.AmqpFrame.new(neotales.amqp.FRAME_METHOD, 1u16, payload)
let bytes = frame.encode()?
let decoded = neotales.amqp.decode_frame(bytes.clone())?
assert decoded.frame_type == 1u8
match neotales.amqp.try_decode_frame(bytes.clone(), 0u32)? {
    .Some(pair) => assert pair.0.frame_type == 1u8,
    .None => assert false,
}
match neotales.amqp.try_decode_frame(bytes[0u64..5u64].to_vec(), 0u32)? {
    .Some(_) => assert false,
    .None => (),
}
```

Frame constants: `FRAME_METHOD` (1), `FRAME_HEADER` (2), `FRAME_BODY` (3), `FRAME_HEARTBEAT` (8), `FRAME_END` (206). `AmqpFrame.encode_with_frame_max(frame, frame_max)` enforces a negotiated maximum while encoding. Negotiation helpers: `negotiate_channel_max(client, server)`, `negotiate_frame_max(client, server)`, `negotiate_heartbeat(client, server)`; body chunking: `body_chunk_count(body_len, frame_max)`, `max_body_chunk(frame_max)`. `amqp_protocol_header()` returns the 8-byte `AMQP` header. The `encode_*` and `parse_*` function families in `wire.blood` cover channel open/close, connection open/tune, confirm select, basic.qos/get/consume/cancel/ack/nack/reject, and queue/exchange declare/delete/purge/bind/unbind payloads; `plain_sasl_response(username, password)` builds the PLAIN response.

Field tables: `encode_field_table(entries)`, `decode_field_table(bytes)`, `encode_field_array(items)`, `decode_field_array(bytes)`, with `AmqpFieldValue` variants (`Bool`, `I8`, `U8`, `I16`, `U16`, `I32`, `U32`, `I64`, `U64`, `F32`, `F64`, `Decimal`, `LongString`, `ByteArray`, `Timestamp`, `FieldTable`, `FieldArray`, `Null`) and builders such as `AmqpFieldValue.long_string(s)` and `AmqpFieldValue.int(n)`. Pass table arguments to `queue_bind(queue, exchange, routing_key, arguments)` or `with_arguments(...)` builders.
