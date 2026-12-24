# neotales.docker

Typed Docker Engine API v1.47 client models, an owned HTTP/1.1 wire
codec, a classic USTAR build-context archiver, and a mockable transport
service — in pure Blood over `std.json`, `std.bytes.Bytes`,
`std.enc`, and `std.sys.Net`. It is a bounded slice of
[`neotales-docker`](https://github.com/neotales/rs-docker): the models
and routes listed below, not the full Engine surface (no Swarm,
plugins, BuildKit sessions, SSH, or TLS).

## Install

This package lives at `lib/docker/engine` in the `neotales/blood`
workspace (`package.blood` declares `neotales.docker` 0.1.0, zero
external dependencies). Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/docker/engine
```

All symbols live in the `neotales.docker` namespace.

## Transport: fixture, TCP, or Unix socket

`DockerClient` never dials anything itself; it calls the provided
`DockerTransport` service, so tests are deterministic and the wire
shape is inspectable.

```blood
pub service DockerTransport {
    fn round_trip(request: DockerRequest) -> DockerResponse fails { DockerError }
    fn recorded() -> Vec<DockerRequest>
}
```

- `DockerTransport.Fixture(responses)` — a scripted queue behind a
  mutex. Each `round_trip` records the request and answers with the
  next scripted `DockerResponse`, in order; an exhausted script fails
  with `Transport`. `recorded()` returns every request carried, in
  order, so tests can assert method, path, and body.
- `DockerTransport.Tcp(address)` — one short-lived plain-HTTP
  connection per request to an address such as `"127.0.0.1:2375"`
  (`needs { std.sys.Net }`), with a 10 s connect timeout. The request
  encoder emits `Connection: close`; the response is read to EOF and
  parsed, bounded by `MAX_RESPONSE_BYTES` (16 MiB — the read loop
  probes one byte past the cap and fails `Transport` instead of
  growing without bound).
- `DockerTransport.Unix(socket_path)` — the same one-connection-per-
  request shape over an `AF_UNIX` stream socket such as
  `"/var/run/docker.sock"`, carried by a small per-OS C shim
  (`c/uds_unix.c` on Linux/macOS, an unsupported stub on Windows).
  The shim's split open-send/recv/close ABI sends the request
  exactly once (never retried on a second connection, so mutating
  calls stay at-most-once) and the Blood side reads the response in
  chunks capped at 32 MiB total. Sockets are close-on-exec with
  30 s send/receive timeouts and per-call `SIGPIPE` suppression
  (no process-global signal changes). Wire the native service
  beside it at an authorized root; `is_uds_supported()` probes the
  platform first. External consumers
  need `Dep { name: "neotales.docker", allow_ffi: true }`.

```blood
test "ping against a fixture" {
    let scripted: Vec<DockerResponse> = [DockerResponse.text(200, "OK")]
    provide { DockerTransport.Fixture(scripted) } {
        assert DockerClient.new().ping()? == "OK"
        assert DockerTransport.recorded()[0].path == "/_ping"
    }
}
```

Against a local daemon over the Unix socket:

```blood
provide { neotales.docker.UdsSys } {
    assert neotales.docker.is_uds_supported()
    provide { neotales.docker.DockerTransport.Unix("/var/run/docker.sock") } {
        assert DockerClient.new().ping()? == "OK"
    }
}
```

## Client

`DockerClient` defaults to the `v1.47` path prefix
(`DockerClient.with_api_version("v1.47")` to pin another). Every
method `needs { DockerTransport }`, fails with `DockerError`, and
turns any non-2xx status into `DockerError.Http` carrying the
redacted body text (`start_container`/`stop_container` also accept
the daemon's `304` already-in-state answer).

| Method | Route | Returns |
| --- | --- | --- |
| `ping()` | `GET /_ping` | body text (`"OK"`) |
| `version()` | `GET /version` | `SystemVersion` |
| `info()` | `GET /info` | `SystemInfo` |
| `list_containers(all)` | `GET /containers/json?all=…` | `Vec<ContainerSummary>` |
| `inspect_container(id)` | `GET /containers/{id}/json` | `ContainerInspect` |
| `create_container(req)` / `create_container_full(req)` | `POST /containers/create?name=…` | id / `CreateContainerResult` |
| `start_container(id)` | `POST /containers/{id}/start` | `()` |
| `stop_container(id, seconds)` | `POST /containers/{id}/stop?t=…` | `()` |
| `remove_container(id, opts)` | `DELETE /containers/{id}?force=…&v=…` | `()` |
| `list_images()` | `GET /images/json` | `Vec<ImageSummary>` |
| `list_volumes()` | `GET /volumes` | `Vec<VolumeInfo>` (unwraps `Volumes`) |
| `create_volume(req)` | `POST /volumes/create` | `VolumeInfo` |
| `remove_volume(name, force)` | `DELETE /volumes/{name}?force=…` | `()` |
| `list_networks()` | `GET /networks` | `Vec<NetworkInfo>` |
| `create_network(req)` / `create_network_full(req)` | `POST /networks/create` | id / `CreateNetworkResult` |
| `remove_network(id)` | `DELETE /networks/{id}` | `()` |
| `wait_container(id)` | `POST /containers/{id}/wait?condition=not-running` | `ContainerWaitResult` |
| `pull_image(ref)` | `POST /images/create?fromImage=…&tag=…` | `()` (first in-stream error record surfaces as `Http`) |
| `remove_image(name, force)` | `DELETE /images/{name}?force=…` | `()` |
| `image_exists(ref)` | `GET /images/{ref}/json` | `bool` (404 → `false`) |
| `put_archive(id, path, tar_bytes)` | `PUT /containers/{id}/archive?path=…` | `()` |
| `container_logs(id, opts)` | `GET /containers/{id}/logs` | decoded `Vec<LogFrame>` |
| `exec_create(id, cfg)` | `POST /containers/{id}/exec` | exec id |
| `exec_start(id)` / `exec_start_demuxed(id)` | `POST /exec/{id}/start` | frames / `(stdout, stderr)` |
| `exec_inspect(id)` | `GET /exec/{id}/json` | `ExecInspect` |
| `events(since, until)` | `GET /events?since=…&until=…` | `Vec<DockerEvent>` (bounded window) |
| `attach_container_logs(id)` | `POST /containers/{id}/attach?logs=1&stdout=1&stderr=1` | `(stdout, stderr)` demultiplexed |

Boolean-flag parameters are grouped into option structs:
`RemoveContainerOptions { force, remove_volumes }` and
`ContainerLogsOptions { stdout, stderr }`.

```blood
pub fn demo(client: DockerClient) -> str needs { DockerTransport } fails { DockerError } {
    let req = CreateContainerRequest.new("alpine:3.20")
    req.name = "demo"
    req.command = ["echo", "hi"]
    req.env = ["MODE=test"]
    let id = client.create_container(req)?
    client.start_container(id)?
    id
}
```

## Models

Decoded from `std.json.Value`; unknown daemon members are ignored and
omitted members decode to zero values, so a newer daemon's extra
fields never break decoding. Numbers sent as strings or integers both
decode.

- `DockerEvent` (`event_type`, `action`, `actor_id`, `time`, and the
  verbatim `raw_json` line), `SystemVersion`, `SystemInfo`, `ContainerSummary` (with
  `ContainerPort`), `ContainerInspect`, `PortBinding`, `CreateContainerRequest`
  (`to_json()` emits the create body, omitting empty members),
  `CreateContainerResult`, `ImageSummary`, `VolumeInfo`,
  `NetworkInfo`, `CreateVolumeRequest`, `CreateNetworkRequest` +
  `CreateNetworkResult`, `ContainerWaitResult`, `ExecConfig` +
  `ExecCreated`, `ExecStartBody`, `ExecInspect`.
- Every model has `from_value(std.json.Value)`; `parse_json_value` /
  `parse_json_bytes` map JSON syntax failures to `DockerError.Malformed`
  without echoing the input.

## HTTP wire codec

- `DockerRequest` (`new`, `get`, `post`, `delete`, `put`,
  `with_header`, `with_body`, `with_json`, `with_registry_auth`,
  `to_bytes`/`encode`)
  encodes `METHOD path HTTP/1.1`, `Host: docker`, caller headers,
  `Content-Length` when a body exists, and `Connection: close`.
  Encoding validates the request line and headers and fails
  `Invalid` on anything that could break the framing: a non-token
  method, a path not starting with `/` or containing whitespace,
  controls, `#`, or a second `?`, a non-token header name, CR/LF/
  NUL/control bytes in a header value, or a caller `Host`/
  `Content-Length`/`Connection` header duplicating the encoder's
  own. CRLF/header injection never reaches the wire.
- `escape_path_segment(s)` percent-encodes one whole path segment
  with the component set (`/` → `%2F`, `:` → `%3A`, `%` → `%25`,
  space → `%20`, …); every client route escapes its id/name/image
  segment with it, so caller text cannot traverse or break out.
- `parse_response` / `parse_response_text` parse the status line and
  headers, then decode the body by `Transfer-Encoding: chunked`
  (extensions and trailers handled, every chunk boundary CRLF-
  checked), `Content-Length`, or read-to-EOF. Framing is strict:
  CRLFCRLF head terminator only, exactly three status digits in
  `100..=599` (the full multi-word reason phrase is kept), a
  parseable `Content-Length` that agrees across duplicates, no
  `Transfer-Encoding` + `Content-Length` combination, and
  `chunked` matched as a whole token. Truncated or malformed
  framing — including chunk sizes that would overflow `u64` —
  fails `Malformed` rather than trapping or silently truncating.
- `encode_query(params)` / `path_with_query(path, params)`
  percent-encode keys and values with the component set (`/` → `%2F`,
  space → `%20`, `&` → `%26`), so values cannot break out of their
  query pair.
- `encode_registry_auth(RegistryAuth { username, password, email,
  server })` builds the `X-Registry-Auth` value: URL-safe base64
  (padded `=`; `-`/`_` instead of `+`/`/`, the alphabet Docker
  Engine's Go decoder accepts) of the JSON credential object
  (`server` maps to `serveraddress`; empty `email`/`server` are
  omitted).

### Redaction

Registry credentials are the one secret this client handles, and the
contract is:

- `DockerRequest.describe()` prints only `METHOD path` with any
  query string replaced wholesale by `?<redacted>` — never a body,
  a header value, or a query value.
- `DockerRequest.redacted_headers()` replaces every credential
  header value with `<redacted>` (case-insensitive):
  `X-Registry-Auth`, `X-Registry-Config`, `Authorization`,
  `Proxy-Authorization`, `Cookie`, `Set-Cookie`, `X-Api-Key`.
- `DockerError.describe()` runs `redact_registry_auth` over the
  message: header-shaped credential values (tabs/multiple spaces,
  `=` or `:` separators, and JSON-quoted `"Name": "value"` spellings
  all count) are replaced to end-of-line (or the closing quote), and
  bare strong base64-looking tokens (48+ alphabet characters mixing
  cases and digits — an encoded credential's shape, unlike a hex
  digest) are replaced wherever they appear. A logged error can
  therefore never carry the credential back out. Values are still
  written to the wire where they belong (`to_bytes`).
- The client goes one step further for requests that carry
  credentials: on a non-2xx answer the response body is withheld
  wholesale (fixed placeholder text, status preserved) before it
  can reach `DockerError` at all.

## Log frames

Docker's multiplexed stream (non-TTY `GET …/logs`) is decoded by
`decode_log_frames(bytes) -> Vec<LogFrame>`: an 8-byte header (stream
byte `0`/`1`/`2` = stdin/stdout/stderr, three reserved bytes,
big-endian `u32` length) plus payload, repeated. Truncated headers,
unknown stream bytes, non-zero reserved bytes (so an unframed TTY
stream is rejected, not mis-decoded), and declared lengths over
`MAX_FRAME_BYTES` (8 MiB) fail `Malformed`.
`LogFrame.encode()` writes the same framing (used by tests and
fixtures), `LogFrame.text()` is lossy UTF-8 payload text, and
`LogStream.byte()` / `.name()` give the wire byte and canonical name.

`demux_docker_stream(raw) -> (Vec<u8>, Vec<u8>)` splits a raw
multiplexed body into `(stdout, stderr)` payloads (stdin frames are
dropped), and `demux_docker_stream_text(raw)` returns both streams'
lossy text concatenated — the form most assertions want.

## Events and attach

`client.events(since, until)` takes a bounded Unix-timestamp window
and parses the NDJSON stream with `parse_docker_events_ndjson(body)` —
blank and malformed lines are skipped, so a truncated tail never
discards events already read. The bound matters: an `until` in the
future makes the daemon hold the connection open streaming, which
never returns over a read-to-EOF transport. Query a window that has
already elapsed (the daemon compares event `timeNano` against the
whole-second bound, so allow a second past the actions of interest):

```blood
let events = client.events(since, until)?
for event in events {
    // event.event_type, event.action, event.actor_id, event.time
}
```

`client.attach_container_logs(id)` replays a container's logs via
`POST /containers/{id}/attach?logs=1&stdout=1&stderr=1` and returns
them demultiplexed into `(stdout, stderr)` bytes; on an exited
container the daemon replays and closes the stream.

## Tar build contexts

`TarBuilder` writes classic POSIX USTAR archives in memory for
`POST /build`:

```blood
let builder = TarBuilder.new()
builder.add_file("Dockerfile", std.bytes.of_str("FROM alpine\n"), 420u64)?
builder.add_dir("app", 493u64)?
builder.add_file("app/main.txt", std.bytes.of_str("hi"), 420u64)?
let archive = builder.finish()
```

Headers are 512-byte blocks with a real checksum, octal numeric
fields, `ustar` magic, and zeroed uid/gid/mtime so archives are
deterministic. Names over 100 bytes split into USTAR `prefix`/`name`
at a `/` when possible and fail with `Invalid` otherwise — never a
silent truncation. Numeric fields that overflow their octal width
(mode above `0o7777777`, size at/over 8 GiB) also fail `Invalid`
instead of truncating. `finish()` appends the two terminating zero
blocks; `len()` counts entries.

## Errors

`DockerError` is an `Eq` enum: `Http { status, message }` (message
redacted), `Transport { message }` (dial/send/read/script failures),
`Malformed { message }`, and `Invalid { message }` (caller argument
problems such as an empty container id). `describe()` is safe to log;
`status()` returns the HTTP status or `0`.

## Limits

The default API prefix is `v1.47`; `with_api_version` accepts any
string, but the result must still encode as a clean leading-`/`
path (see the wire-codec validation above). The TCP and Unix layers
are plain HTTP (no TLS, no SSH); the Unix layer is unsupported on
Windows (probe with `is_uds_supported()`); one request per
connection, sent exactly once. Container/image ids, names, and
image references are percent-escaped as whole path segments by the
client, so untrusted text is safe to pass. Responses are bounded
whole bodies (TCP 16 MiB, Unix 32 MiB; log frames 8 MiB each).
Open-ended streaming (events without a bounded `until`, stats
follow, live attach) and image push/build transfer are outside this
slice — `pull_image` consumes the whole chunked progress stream and
surfaces the first in-stream error record's message as `Http`.

## Test

```sh
blood test lib/docker/engine
blood check lib/docker/engine
blood lint lib/docker/engine
```

The fixture suite covers the wire codec, redaction, log framing and
demux, events NDJSON parsing, and every client method's route and
decoding (including `events()` and `attach_container_logs()` over the
fixture transport), plus an `is_uds_supported()` probe and a live
Unix-socket test that pings and versions `/var/run/docker.sock` when
the socket exists and a Docker daemon answers. `package.blood`
declares `neotales.test_containers_lite` under `test_deps`, and
`src/dind_live_tests.blood` adds one live test gated on
`neotales.test_containers_lite.is_available()`: it starts a
`docker:27-dind` daemon (via `dind_request()`, running `dockerd`
directly — the image entrypoint wrapper's ~15 s start-up delay on
this host would blow the per-case test timeout), waits for `_ping`,
then exercises ping/version/info, a bounded `events()` window over
the network lifecycle, network and volume lifecycles,
an `alpine:3.21` pull, a create/start/wait/logs/attach/remove
container cycle, and an exec cycle — all over `DockerTransport.Tcp` —
and removes everything it created. On a Docker-less host the live
bodies skip cleanly.

## Licence

MIT — see the repository `LICENSE.md`.
