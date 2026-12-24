# neotales.amqp

AMQP 0-9-1 client for Blood: a pure-Blood sans-I/O wire codec
(frames, field tables, method payloads, `BasicProperties`) plus a
live client over `std.sys.Net` TCP sockets, exercised against
`rabbitmq:4-alpine` in the integration tests.

## Package

```blood
Package {
    name: "neotales.amqp"
    deps: []
    test_deps: [
        Dep { name: "neotales.test_containers_lite" }
    ]
}
```

There are no runtime dependencies: PLAIN SASL needs no crypto, and
TLS is not implemented yet (see [TLS](#tls)).

Files:

| File | Contents |
| --- | --- |
| `src/error.blood` | `AmqpError` (`InvalidConfig`, `Connection`, `Auth`, `Protocol`, `Server`, `Limit`) with `message()` / `describe()` / `kind()`. Messages never contain the password. |
| `src/config.blood` | `AmqpConfig`, `AmqpUrl` parsing (`amqp://` / `amqps://`), percent-decoding, log-safe `describe()` with the password redacted. |
| `src/types.blood` | `BasicProperties`, `ExchangeDeclareOptions`, `QueueDeclareOptions`, `ConsumeOptions`, `QueueDeclareOk`, `AmqpDelivery`, and the small reply payload structs. |
| `src/table.blood` | `AmqpFieldValue` and the field table / field array codec (depth limit 16, cumulative element limit 4096). |
| `src/wire.blood` | Frame codec (`AmqpFrame`, `try_decode_frame`, `decode_frame`), big-endian cursor helpers, shortstr/longstr, `BasicProperties` encode/decode, and every Connection/Channel/Exchange/Queue/Basic/Confirm method encoder and parser. |
| `src/client.blood` | `AmqpConnection` (handshake, `open_channel`, `close`) and `AmqpChannel` (declare/bind/publish/get/consume/ack/nack/reject/qos/confirm/purge/delete). |
| `src/amqp_tests.blood` | Unit tests: URL/config, redaction, frame and field-table codecs, method codecs, properties bitmask, body chunking, TLS fail-closed. |
| `src/amqp_live_tests.blood` | Live tests against `rabbitmq:4-alpine` via `neotales.test_containers_lite` (skipped when Docker is unavailable). |

## Configuration and URLs

Build a config fluently, or parse a URL:

```blood
let cfg = AmqpConfig.from_url("amqp://alice:s3cr3t@127.0.0.1:5672/myhost")?
// AmqpUrl.parse(url)? gives the parsed parts; .config() builds the config.

let cfg = AmqpConfig.new()
    .with_host("127.0.0.1")        // IP literal (std.sys.Net connects by address)
    .with_port(5672u16)
    .with_username("guest")
    .with_password("guest")
    .with_vhost("/")
    .with_heartbeat(60u16)         // seconds, 0 disables
    .with_frame_max(131072u32)     // validated to 4096..=16777216
    .with_channel_max(0u16)        // 0 = no client-imposed limit
    .with_connect_timeout_ms(10000u64)
    .with_command_timeout_ms(30000u64)
```

URL defaults: port 5672 (`amqp`) / 5671 (`amqps`), user and password
`guest`, vhost `/`. Percent-decoding applies to user, password,
vhost, and query values, so `/%2F` decodes to the vhost `/`.
Bracketed IPv6 literals lose their brackets in `host`. Query
overrides: `heartbeat=`, `frame_max=`/`frameMax=`,
`channel_max=`/`channelMax=`, `connect_timeout_ms=`,
`command_timeout_ms=`.

The password is redacted everywhere it could be logged:

```blood
cfg.describe()
// "amqp://alice@127.0.0.1:5672/myhost (password redacted)"
```

`describe()` (on both `AmqpConfig` and `AmqpUrl`) and every
`AmqpError` message keep the password out, including malformed-URL
errors (which never echo the URL at all).

### TLS

`amqps://` URLs and configs with `with_tls(true)` **fail closed**
before dialing:

```blood
AmqpConnection.connect(cfg)?
// fails AmqpError.Connection { message: "TLS upgrade requires tls.io" }
```

This package has no TLS termination yet (`tls.io`); it never
silently downgrades an `amqps://` config to plaintext.

## Sans-I/O codec

The codec is transport-free: payloads are `Vec<u8>` in and out, so
you can frame, parse, and test AMQP traffic without a socket.

Frames are `type | channel | size | payload | 0xCE` with types
Method `1`, Content Header `2`, Content Body `3`, Heartbeat `8`:

```blood
let frame = AmqpFrame.new(FRAME_METHOD, 1u16, encode_basic_publish("ex", "rk", true, false)?)
let bytes = frame.encode()?                    // bounded by the 16 MiB maximum
let bytes = frame.encode_with_frame_max(131072u32)?

match try_decode_frame(bytes.clone(), 0u32)? {  // .None = need more bytes
    .Some(pair) => {
        let (frame, consumed) = pair
        assert frame.frame_type == 1u8
    }
    .None => (),
}
let frame = decode_frame(bytes.clone())?        // exactly one frame, all bytes
```

`try_decode_frame` validates the frame type, the `0xCE` frame-end
sentinel, and the size against the caller-supplied `frame_max`
(`0` = 16 MiB maximum; values below 4096 are respected exactly,
never silently widened). Body chunking for publishers:
`max_body_chunk(frame_max)` is `frame_max - 8` (minimum 1) and
`body_chunk_count(body_len, frame_max)` counts the Content Body
frames (0 for an empty body).

### Field tables

`AmqpFieldValue` covers the full RabbitMQ type set:
`Bool`, `I8`, `U8`, `I16`, `U16`, `I32`, `U32`, `I64`, `U64`,
`F32`, `F64`, `Decimal { scale, value }`, `LongString` (`'S'`;
`'s'` short strings also decode here), `ByteArray` (`'x'`),
`Timestamp`, `FieldTable`, `FieldArray`, and `Null`:

```blood
let entries: Vec<(str, AmqpFieldValue)> = [
    ("x-count", AmqpFieldValue.I64(3i64)),
    ("x-name", AmqpFieldValue.long_string("blood")),
    ("x-nested", AmqpFieldValue.FieldTable([("leaf", AmqpFieldValue.Bool(true))])),
]
let bytes = encode_field_table(entries.clone())?
let decoded = decode_field_table(bytes.clone())?
let decoded_at = decode_field_table_at(payload, mut pos)?  // embedded in a larger payload
```

Encoding and decoding enforce `MAX_FIELD_TABLE_DEPTH = 16`
containers, `MAX_FIELD_TABLE_ELEMENTS = 4096` (cumulative across
nesting), and a cumulative encoded byte budget of 16 MiB, failing
with `AmqpError.Limit`.

### BasicProperties

All fourteen content properties, encoded as the Content Header
flag bitmask (`content_type` `0x8000` through deprecated
`cluster_id` `0x0004`); `kind` is the AMQP `type` property (also
spelled `message_type` via `with_message_type` / `message_type()`):

```blood
let props = BasicProperties.new()
    .with_content_type("text/plain")
    .with_delivery_mode(2u8)
    .with_correlation_id("corr-1")
    .with_headers([("x-count", AmqpFieldValue.I64(3i64))])
let header_payload = encode_basic_properties(props.clone(), body_len)?
let (body_size, parsed) = decode_basic_properties(header_payload.clone())?
```

### Method payloads

Every method in the live client has a standalone encoder/parser in
`wire.blood` (they return the Method payload, without framing):
Connection `Start`/`StartOk`/`Tune`/`TuneOk`/`Open`/`OpenOk`/
`Close`/`CloseOk`, Channel `Open`/`OpenOk`/`Close`/`CloseOk`,
Exchange `Declare`/`Delete`, Queue
`Declare`/`Bind`/`Unbind`/`Purge`/`Delete`, Basic
`Qos`/`Consume`/`Cancel`/`Publish`/`Deliver`/`Get`/`GetOk`/
`Ack`/`Reject`/`Nack`/`Return`, and Confirm `Select`. Handshake
negotiation helpers (`negotiate_channel_max`, `negotiate_frame_max`,
`negotiate_heartbeat`) and `plain_sasl_response(user, pass)` (the
PLAIN SASL payload `\0user\0pass`) are exported too.

## Live client

```blood
test "example" {
    provide { std.sys.Host } {
        let cfg = AmqpConfig.from_url("amqp://guest:guest@127.0.0.1:5672/")?
        let conn = AmqpConnection.connect(cfg)?
        let ch = conn.open_channel()?
        // ... use the channel ...
        ch.close()    // Channel.Close; the socket stays open
        conn.close()  // Connection.Close; the socket closes
    }
}
```

Hosts must be IP literals (`std.sys.Net` connects by address).
`AmqpConnection.connect` sends `AMQP\x00\x00\x09\x01`, answers
`Connection.Start` with PLAIN SASL, negotiates
`channel_max`/`frame_max`/`heartbeat` from `Connection.Tune`, and
opens the vhost; any handshake failure closes the socket.
Broker `Connection.Close` replies are sanitized: access-refused
codes (403/320) become `AmqpError.Auth`, 404 becomes a generic
`Server` error, and the broker's reply text is never echoed.

Channels share the connection's session state
(`Shared<Mutex<AmqpSession>>`): buffered socket bytes survive
channel open/close, and closing the connection makes later channel
operations fail closed instead of touching a reused descriptor.
Connection and channel handles are linear — `close` them gracefully
and release each handle exactly once (`defer conn.release()` /
`defer ch.release()` beside creation). While any RPC waits for the
broker, Heartbeat frames are answered automatically (non-empty
heartbeats are a protocol error), `Basic.Deliver` messages that
arrive mid-RPC are buffered (bounded) for `next_delivery`,
`Basic.Return` messages are buffered separately for
`take_returns()`, and a `Basic.Get` only ever returns its own
`Basic.GetOk`. There is no background reader: heartbeats are only
sent/answered while a call is waiting on the broker.

### Publish, poll with Basic.Get, ack

```blood
let ch = conn.open_channel()?
ch.exchange_declare("blood.ex", "direct", ExchangeDeclareOptions.new())?
let declared = ch.queue_declare("blood.q", QueueDeclareOptions.new().with_durable(true))?
assert declared.queue == "blood.q"
ch.queue_bind("blood.q", "blood.ex", "rk1", [])?

let props = BasicProperties.new()
    .with_content_type("text/plain")
    .with_delivery_mode(2u8)
    .with_correlation_id("corr-1")
    .with_message_id("msg-1")
    .with_headers([("x-count", AmqpFieldValue.I64(3i64))])
ch.basic_publish("blood.ex", "rk1", false, false, props.clone(), std.bytes.of_str("hello amqp"))?

match ch.basic_get("blood.q", false)? {
    .Some(delivery) => {
        assert std.text.from_utf8_lossy(delivery.content.clone()) == "hello amqp"
        ch.basic_ack(delivery.delivery_tag, false)?
    }
    .None => (),  // Basic.GetEmpty: queue was empty
}
```

`basic_publish` chunks the body into Content Body frames bounded
by the negotiated `frame_max - 8` (an empty body sends no Body
frames); bodies over 16 MiB fail with `AmqpError.Limit` before
anything is sent, matching the decoder cap. `queue_unbind`, `queue_purge` (returns the purged count),
`queue_delete` (returns the held count), `exchange_delete`,
`basic_qos(prefetch_size, prefetch_count, global)`, `basic_reject`,
and `basic_nack` follow the same shape.

> RabbitMQ 4 note: declaring a transient (non-durable)
> non-exclusive queue fails with broker error 541
> (`transient_nonexcl_queues` is deprecated and not permitted by
> default). Declare durable (or exclusive) queues against
> RabbitMQ 4, as the live tests do.

### Consume, nack with requeue, ack, cancel

```blood
let tag = ch.basic_consume("blood.q", "ctag-1", ConsumeOptions.new())?
// tag is the requested tag, or the broker-assigned one when "" was passed.

match ch.next_delivery(5000u64)? {   // .None on timeout
    .Some(delivery) => {
        ch.basic_nack(delivery.delivery_tag, false, true)?   // requeue
    }
    .None => (),
}
match ch.next_delivery(5000u64)? {
    .Some(redelivered) => {
        assert redelivered.redelivered
        ch.basic_ack(redelivered.delivery_tag, false)?
    }
    .None => (),
}
ch.basic_cancel(tag.clone())?
```

`next_delivery(timeout_ms)` polls with a deadline (non-blocking
recv + `std.sys.Clock`), answers Heartbeat frames as they arrive,
sends proactive heartbeats during long waits (peer silence beyond
`2 * heartbeat` fails with `Connection`), preserves a partially
assembled delivery across timeouts, and fails with `Server` after
draining buffered deliveries if the broker cancels the consumer
(`Basic.Cancel`).
`ConsumeOptions` carries `no_local`, `no_ack`, `exclusive`, an
optional `prefetch_count` (sent as `Basic.Qos` before consuming),
and extension `arguments`.

### Publisher confirms

```blood
ch.confirm_select()?
ch.basic_publish("ex", "rk", false, false, BasicProperties.new(), std.bytes.of_str("confirmed"))?
// With confirms enabled, basic_publish waits for the broker Ack
// (a Nack fails the call; a timeout fails and poisons the channel).
// wait_for_confirm then reports the recorded outcome (false after
// a Nack or timeout, never a false ack):
assert ch.wait_for_confirm(5000u64)?
```

## Tests

```bash
blood test lib/amqp   # unit tests + live rabbitmq:4-alpine tests
blood check
blood lint
```

The live tests (`src/amqp_live_tests.blood`) start
`rabbitmq:4-alpine` through `neotales.test_containers_lite`
(`.publish(5672u16).wait_log("Server startup complete", 60000u64).wait_tcp(5672u16, 60000u64)`,
always `defer container.stop()` right after `start()`) and cover
connect/channel open, declare/bind/unbind, publish+get+ack,
consume+nack-requeue+ack+cancel, publisher confirms, QoS,
purge/delete, heartbeat answering, delivery timeouts, reject,
and clean channel/connection close. When Docker is unavailable
they assert the harness is unavailable and otherwise do not run.
