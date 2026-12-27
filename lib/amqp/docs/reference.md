# neotales.amqp reference

Package `neotales.amqp` implements AMQP 0-9-1 over TCP: URL/config parsing (`config.blood`), the frame codec (`wire.blood`), field tables (`table.blood`), method types (`types.blood`), and the socket client (`client.blood`). Errors are `AmqpError` (`InvalidConfig`, `Connection`, `Auth`, `Protocol`, `ServerClose` variants) classified by `kind()`, `message()`, and `describe()`.

## Client surface

Connection: `AmqpConnection.connect(config)`, `open_channel()`, `close()`, `release()`, `is_closed()`, `config()`, `heartbeat()`, `frame_max()`, `channel_max()`.

Channel: `basic_publish(exchange, routing_key, options, properties, body)`, `basic_consume(queue, consumer_tag, options)`, `next_delivery(timeout_ms)`, `basic_get(queue, no_ack)`, `basic_ack(delivery_tag, multiple)`, `basic_nack(delivery_tag, options)`, `basic_reject(delivery_tag, requeue)`, `basic_cancel(consumer_tag)`, `basic_qos(prefetch_size, prefetch_count, global)`, `confirm_select()`, `confirm_mode()`, `wait_for_confirm(timeout_ms)`, `queue_declare(name, options)`, `queue_bind(queue, exchange, routing_key, arguments)`, `queue_unbind(queue, exchange, routing_key, options)`, `queue_delete(name, options)`, `queue_purge(queue, nowait)`, `exchange_declare(name, kind, options)`, `exchange_delete(name, options)`, `take_returns()`, `channel_id()`, `is_closed()`, `close()`, `release()`.

Config defaults: port 5672 (`DEFAULT_AMQP_PORT`), TLS port 5671 (`DEFAULT_AMQPS_PORT`), heartbeat 60 (`DEFAULT_HEARTBEAT`), frame_max 131072 (`DEFAULT_FRAME_MAX`), with `MIN_FRAME_MAX` 4096 and `MAX_FRAME_BYTES` 16 MiB. Pending-delivery caps: `MAX_PENDING_DELIVERIES` (10000), `MAX_PENDING_DELIVERY_BYTES` (32 MiB), `MAX_PENDING_RETURNS` (64), `MAX_PENDING_RETURNS_BYTES` (16 MiB). Field-table limits: `MAX_FIELD_TABLE_DEPTH` (16), `MAX_FIELD_TABLE_ELEMENTS` (4096).

Wire helpers include `amqp_percent_decode(s)`, `decode_frame(buf)`, `try_decode_frame(buf, frame_max)`, `is_valid_frame_type(frame_type)`, the `encode_*` / `parse_*` method payload functions, and big-endian push/read helpers (`push_be16/32/64`, `read_be16`, and siblings).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| AMQP 0-9-1 connection handshake (start/tune/open) over TCP | TLS (`amqps://` and `with_tls(true)` fail closed at connect with "TLS upgrade requires tls.io") |
| Channels: exchange/queue declare, bind, unbind, delete, purge | Hostnames at dial time (hosts must be IP literals for `std.sys.Net`) |
| Publish with properties and mandatory/immediate flags, returned-message draining | Transactions (`tx.*` methods) |
| Consume push (`next_delivery`) and pull (`basic_get`), ack/nack/reject/cancel, qos | Streams and quorum-queue specific extensions beyond declare arguments |
| Publisher confirms (`confirm_select`, `wait_for_confirm`) | Consumer cancellation notifications beyond the `basic_cancel` flow |
| Frame codec, heartbeat negotiation, PLAIN SASL, field tables and arrays | AMQP 1.0 |
