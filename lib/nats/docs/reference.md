# neotales.nats reference

Package `neotales.nats` speaks the NATS text protocol over TCP (`wire.blood`), with connection management in `client.blood`, configuration in `config.blood`, NKey helpers in `nkey.blood`, and a JetStream subset in `jetstream.blood`. Errors are `NatsError` variants (`InvalidConfig`, `Connection`, `Tls`, `Auth`, `Timeout`, `Protocol`, `Server`, `Limit`, `Closed`, `NotFound`) classified by `kind()`, `message()`, and `describe()`.

## Core client

`NatsClient.connect(cfg)`, `publish(subject, payload)`, `publish_with_reply(subject, reply_to, payload)`, `publish_with_headers(subject, headers, payload)`, `publish_with_headers_and_reply(subject, reply_to, headers, payload)`, `subscribe(subject)`, `subscribe_queue(subject, queue_group)`, `flush()`, `close()`, `is_closed()`, `config()`, `server_info()`, `request(subject, payload, timeout_ms)`, `request_with_headers(subject, headers, payload, timeout_ms)`. `Subscription.next_message(sub, client, timeout_ms)`, `unsubscribe(sub, client, max_msgs)`. `NatsMessage.new(subject, payload)`, `payload_text()`, `payload_str()`, `header(name)`, `headers_all(name)`. `make_inbox_subject()`, `sanitize_server_err(raw)`.

## Config and auth

`NatsConfig.new()`, `from_url(raw)`, `from_parsed_url(u)`, `validate()`, `describe()`, builders `with_host`, `with_port`, `with_name`, `with_tls(on)`, `with_token`, `with_user_pass(user, pass)`, `with_nkey_seed(seed)`, `with_auth(auth)`, `with_connect_timeout_ms`, `with_request_timeout_ms`. `NatsAuth.None`, `Token { token }`, `UserPass { user, pass }`, `NKey { seed }`. `NatsUrl.parse(raw)`, `new(host, port, user, pass, token, tls)`, `describe()`, `auth()`, `tls()`, `to_config()`.

## JetStream subset

`StreamConfig.new(name)` with `with_subjects`, `with_storage`, `with_max_bytes`, `with_max_msgs`, `to_json()`; `ConsumerConfig.new(durable_name)` with `with_ack_policy`, `with_deliver_policy`, `with_filter_subject`, `with_max_deliver`, `to_json()`. Operations: `js_create_stream(client, cfg, timeout_ms)`, `js_stream_info(client, stream, timeout_ms)`, `js_delete_stream(client, stream, timeout_ms)`, `js_publish(client, subject, payload, timeout_ms)`, `js_publish_with_headers(client, subject, headers, payload, timeout_ms)`, `js_create_consumer(client, stream, cfg, timeout_ms)`, `js_fetch_next(client, stream, consumer, batch, expires_ms)`. Decoders: `decode_stream_info`, `decode_consumer_info`, `decode_pub_ack`, `check_js_error(root)`, `validate_js_name(name)`. Info types: `StreamInfo.new()`, `ConsumerInfo.new()`, `PubAck.new()`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Core pub/sub, wildcard subscriptions, queue groups | TLS connections (`tls://`, `nats+tls://`, `with_tls(true)` and TLS-requiring servers fail closed with `NatsError.Tls`) |
| Request-reply with generated inboxes | WebSocket transport |
| Header blocks (`HPUB`/`HMSG`, statuses and descriptions) | Leaf nodes, gateways and clustering configuration |
| Token, user/pass and NKey authentication | JWT/operator auth and credential files |
| JetStream: create/info/delete stream, publish with ack, create consumer, fetch batch | Object store, key-value, scheduled consumers and pull-subscribe ergonomics beyond `js_fetch_next` |
| Bounded buffering per subscription (`MAX_PENDING_PER_SUB`, `MAX_SUB_QUEUE_BYTES`) | Automatic reconnect; a failed connection fails closed instead |
