# neotales.nats recipes

Examples use Blood 0.0.29 and the exported API of `neotales.nats`. Core messaging needs `std.sys.Net`, `std.sys.Clock`, and (for connect) `std.sys.Dns` at the root; request-reply and JetStream also need `std.sys.Random`. Tests live in `src/nats_tests.blood` and `src/nats_live_tests.blood`.

## Connect and exchange a message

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

`NatsClient.connect(cfg)` performs the INFO/CONNECT handshake; `client.server_info()` returns the parsed `ServerInfo`, `client.config()` the config it connected with, and `client.is_closed()` the state. `flush()` drains pending writes. `close()` sends the unload sequence and closes the socket.

## Configure by URL or builders

```blood
let from_url = neotales.nats.NatsConfig.from_url("nats://alice:secret@127.0.0.1:4222")?
let built = neotales.nats.NatsConfig.new()
    .with_host("db.internal")
    .with_port(4223u16)
    .with_token("tok-secret-1")
    .with_name("blood-client")
    .with_connect_timeout_ms(5000u64)
    .with_request_timeout_ms(7000u64)
built.validate()?
let url = neotales.nats.NatsUrl.parse("nats://user:pass@host:4222")?
let cfg = url.to_config()
```

Defaults: host `localhost`, port 4222, no auth, no name, both timeouts 10000 ms. URL schemes: `nats://`, `tls://`, and `nats+tls://` (the TLS forms parse, then fail closed at connect). `describe()` redacts passwords and tokens. Auth builders: `with_token(token)`, `with_user_pass(user, pass)` (sets `NatsAuth.UserPass`), `with_auth(NatsAuth.Token { token })` and siblings, and `with_nkey_seed(seed)` (sets `NatsAuth.NKey`). `NatsUrl.new(host, port, user, pass, token, tls)` builds a URL value directly; `NatsConfig.from_parsed_url(u)` converts it.

## Publish variants

```blood
client.publish("orders.created", std.bytes.of_str("order-1"))?
client.publish_with_reply("orders.created", "replies.42", std.bytes.of_str("order-1"))?
client.publish_with_headers("orders.created", [("X-Order", "2")], std.bytes.of_str("order-2"))?
client.publish_with_headers_and_reply("orders.created", "replies.42", [("X-Order", "3")], std.bytes.of_str("order-3"))?
```

Publish subjects are validated: wildcards, whitespace, controls, and empty dot tokens fail `NatsError.InvalidConfig`. Subscribe subjects may use the `*` and `>` wildcards.

## Subscribe, queue groups and unsubscribe

```blood
let sub = client.subscribe("jobs.>")?
let queue_sub = client.subscribe_queue("jobs.>", "workers")?
match sub.next_message(mut client, 5000u64)? {
    .Some(msg) => assert msg.payload_text().len() > 0u64,
    .None => (),
}
sub.unsubscribe(mut client, .None)?
```

`Subscription.next_message(sub, mut client, timeout_ms)` returns `Option<NatsMessage>`; `.None` means the timeout elapsed. `unsubscribe(sub, mut client, max_msgs)` accepts `.Some(limit)` to stop after that many more messages or `.None` to unsubscribe immediately. Message readers: `payload_text()` (lossy UTF-8), `payload_str()` (fails `NatsError` on invalid UTF-8), `header(name)`, `headers_all(name)`, and `NatsMessage.new(subject, payload)` to build one.

## Request-reply

```blood
let reply = client.request("orders.create", std.bytes.of_str("order-9"), 5000u64)?
assert reply.payload_text() == "created"
let reply2 = client.request_with_headers("orders.create", [("X-Trace", "t-1")], std.bytes.of_str("order-10"), 5000u64)?
```

`request` creates a one-shot inbox subscription (`make_inbox_subject()`, needs `std.sys.Random`), publishes with that reply subject, and waits up to `timeout_ms`, failing `NatsError.Timeout` on expiry.

## NKeys

```blood
let public = neotales.nats.nkey_public_from_seed(seed)?
let (pubkey, signature) = neotales.nats.sign_nkey_nonce(seed, nonce)?
let cfg = neotales.nats.NatsConfig.new().with_nkey_seed(seed)
```

Supporting helpers: `decode_nkey_seed(seed_str)` (`NKeySeed`), `encode_nkey_public(prefix, pubkey)`, `encode_nkey_seed(prefix, seed)`, `base32_nopad_encode(data)`, `base32_nopad_decode(text)`, `base64url_nopad_encode(data)`, and `crc16_xmodem(data)`.

## Wire-level helpers

```blood
let ping = neotales.nats.encode_ping()
let pong = neotales.nats.encode_pong()
let pub_bytes = neotales.nats.encode_pub("subject", .None, std.bytes.of_str("payload"))?
let sub_bytes = neotales.nats.encode_sub("subject.>", 7u64, .Some("workers"))?
let connect = neotales.nats.ConnectOptions.new().to_json()
let validated = neotales.nats.validate_publish_subject("orders.created")?
```

`parse_server_frame(buf)` returns `Option<(ServerFrame, consumed)>`; `ServerFrame` covers `Info`, `Msg`, `HMsg`, `Ping`, `Pong`, `Ok`, and error frames. `decode_headers(raw)` and `encode_headers(headers)` handle `NATS/1.0` header blocks; `encode_hpub(subject, reply_to, headers, payload)` builds a header publish. `parse_server_info(json_text)` parses the greeting. Limits: `MAX_SUBJECT_BYTES` (4096), `MAX_FRAME_BYTES` (64 MiB), `MAX_CONTROL_LINE_BYTES` (65536), `MAX_HEADER_BYTES` (65536), `MAX_HEADER_COUNT` (256), `MAX_PENDING_PER_SUB` (10000), `MAX_SUB_QUEUE_BYTES` (32 MiB).

## JetStream subset

```blood
let stream_cfg = neotales.nats.StreamConfig.new("ORDERS")
    .with_subjects(["orders.>"])
    .with_storage("file")
    .with_max_msgs(100000u64)
let created = neotales.nats.js_create_stream(mut client, stream_cfg, 10000u64)?
let ack1 = neotales.nats.js_publish(mut client, "orders.created", std.bytes.of_str("order-1"), 10000u64)?
let ack2 = neotales.nats.js_publish_with_headers(mut client, "orders.created", [("X-Order", "2")], std.bytes.of_str("order-2"), 10000u64)?
let consumer_cfg = neotales.nats.ConsumerConfig.new("worker1")
    .with_filter_subject("orders.>")
    .with_ack_policy("explicit")
    .with_deliver_policy("all")
    .with_max_deliver(5u64)
let consumer = neotales.nats.js_create_consumer(mut client, "ORDERS", consumer_cfg, 10000u64)?
let batch = neotales.nats.js_fetch_next(mut client, "ORDERS", "worker1", 10u64, 5000u64)?
let info = neotales.nats.js_stream_info(mut client, "ORDERS", 10000u64)?
let removed = neotales.nats.js_delete_stream(mut client, "ORDERS", 10000u64)?
```

`StreamConfig` builders: `with_subjects`, `with_storage`, `with_max_bytes`, `with_max_msgs`, and `to_json()`. `ConsumerConfig` builders: `with_ack_policy`, `with_deliver_policy`, `with_filter_subject`, `with_max_deliver`, and `to_json()`. Responses decode with `decode_stream_info(json_text)`, `decode_consumer_info(json_text)`, and `decode_pub_ack(json_text)`; `check_js_error(root)` converts a JetStream error payload into `NatsError`. Stream and consumer names validate with `validate_js_name(name)`. Verify exact builder arguments in `src/jetstream.blood` and the live tests before copying policy strings into production code.
