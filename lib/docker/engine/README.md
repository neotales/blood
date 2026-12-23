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
  (`needs { std.sys.Net }`). The request encoder emits
  `Connection: close`, and the response is read to EOF and parsed.
- `DockerTransport.Unix(socket_path)` — the same one-connection-per-
  request shape over an `AF_UNIX` stream socket such as
  `"/var/run/docker.sock"`, carried by a small per-OS C shim
  (`c/uds_unix.c` on Linux/macOS, an unsupported stub on Windows).
  Wire the native service beside it at an authorized root;
  `is_uds_supported()` probes the platform first. External consumers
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
turns an HTTP error status into `DockerError.Http` carrying the
redacted body text.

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
| `pull_image(ref)` | `POST /images/create?fromImage=…&tag=…` | `()` (stream errors surface as `Http`) |
| `remove_image(name, force)` | `DELETE /images/{name}?force=…` | `()` |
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
  `ContainerPort`), `ContainerInspect`, `CreateContainerRequest`
  (`to_json()` emits the create body, omitting empty members),
  `CreateContainerResult`, `ImageSummary`, `VolumeInfo`,
  `NetworkInfo`, `CreateVolumeRequest`, `CreateNetworkRequest` +
  `CreateNetworkResult`, `ContainerWaitResult`, `ExecConfig` +
  `ExecCreated`, `ExecStartBody`, `ExecInspect`.
- Every model has `from_value(std.json.Value)`; `parse_json_value` /
  `parse_json_bytes` map JSON syntax failures to `DockerError.Malformed`
  without echoing the input.

## HTTP wire codec

- `DockerRequest` (`new`, `get`, `post`, `delete`, `with_header`,
  `with_body`, `with_json`, `with_registry_auth`, `to_bytes`)
  encodes `METHOD path HTTP/1.1`, `Host: docker`, caller headers,
  `Content-Length` when a body exists, and `Connection: close`.
- `parse_response` / `parse_response_text` parse the status line and
  headers, then decode the body by `Transfer-Encoding: chunked`
  (extensions and trailers handled), `Content-Length`, or
  read-to-EOF. Truncated or malformed framing fails `Malformed`.
- `encode_query(params)` / `path_with_query(path, params)`
  percent-encode keys and values with the component set (`/` → `%2F`,
  space → `%20`, `&` → `%26`), so values cannot break out of their
  query pair.
- `encode_registry_auth(RegistryAuth { username, password, email,
  server })` builds the `X-Registry-Auth` value: base64 of the JSON
  credential object (`server` maps to `serveraddress`; empty
  `email`/`server` are omitted).

### Redaction

Registry credentials are the one secret this client handles, and the
contract is:

- `DockerRequest.describe()` prints only `METHOD path` — never a body
  or a header value.
- `DockerRequest.redacted_headers()` replaces any `X-Registry-Auth`
  value with `<redacted>` (case-insensitive).
- `DockerError.describe()` runs `redact_registry_auth` over the
  message, so a daemon error echoing a credential cannot leak it
  through a log line. The value is still written to the wire where it
  belongs (`to_bytes`).

## Log frames

Docker's multiplexed stream (non-TTY `GET …/logs`) is decoded by
`decode_log_frames(bytes) -> Vec<LogFrame>`: an 8-byte header (stream
byte `0`/`1`/`2` = stdin/stdout/stderr, three reserved bytes,
big-endian `u32` length) plus payload, repeated. Truncated headers,
unknown stream bytes, and over-long lengths fail `Malformed`.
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
silent truncation. `finish()` appends the two terminating zero
blocks; `len()` counts entries.

## Errors

`DockerError` is an `Eq` enum: `Http { status, message }` (message
redacted), `Transport { message }` (dial/send/read/script failures),
`Malformed { message }`, and `Invalid { message }` (caller argument
problems such as an empty container id). `describe()` is safe to log;
`status()` returns the HTTP status or `0`.

## Limits

API version `v1.47` paths only; the TCP and Unix layers are plain
HTTP (no TLS, no SSH); the Unix layer is unsupported on Windows
(probe with `is_uds_supported()`); one request per connection;
container/image ids are interpolated into paths as supplied (pass
daemon ids, not untrusted text, or percent-encode them first).
Open-ended streaming (events without a bounded `until`, stats
follow, live attach) and image push/build transfer are outside this
slice — responses are whole bodies (`pull_image` consumes the whole
chunked progress stream and surfaces in-stream errors as `Http`).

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
