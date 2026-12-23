# neotales.docker.buildkit (Blood)

An explicit BuildKit builder, solve request, progress-event, and fixture
contract with zero external dependencies (Blood `std` only). A Blood port
of [`neotales-docker-buildkit`](https://github.com/neotales/rs-docker/tree/dev/buildkit):
the builder is always named by the caller, a solve never falls back to a
different builder, and the shipped adapter is a deterministic fixture — no
daemon, socket, environment discovery, or Buildx involvement anywhere.

## Install

This package lives at `lib/docker/buildkit` in the `neotales/blood`
workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/docker/buildkit
```

Examples below are from a consuming package, so names carry the
`neotales.docker.buildkit.` prefix.

## Builders are explicit

`BuilderEndpoint.parse` accepts cleartext TCP (`tcp://`/`http://`, explicit
port required), TLS TCP (`https://`), and Unix sockets (`unix:///` or
`unix:/…` with an absolute, contained path). Credentials, queries,
fragments, whitespace/controls, and path-bearing network endpoints are
rejected. `BuilderSelection.new(label, endpoint)` pairs the endpoint with a
diagnostic label that never routes anything.

```blood
let builder = neotales.docker.buildkit.BuilderSelection.new(
    "contract-fixture",
    neotales.docker.buildkit.BuilderEndpoint.parse("https://builder.fixture:9443")?)?
// builder.label() == "contract-fixture"
// builder.endpoint_str() == "https://builder.fixture:9443/"
// builder.endpoint().requires_h2c() == false
```

## Solve requests

`SolveRequest.new(builder, context_bytes, dockerfile)` validates the
bounded context (non-empty, at most 64 MiB) and confines the Dockerfile
path inside the context (no absolute paths, `..`, drive prefixes, or
backslashes). Fluent `with_*` helpers add build args, named contexts,
cache imports/exports (`CacheSpec`), secret mounts (`SecretMount`: env,
file, or inline bytes), SSH mounts (`SshMount`), platforms, tags, stage,
frontend (`BuildFrontend`), `no_cache`, and `pull`. `request.validate()`
re-checks the whole shape; `request.check()` fails with the specific
`BuildKitError` variant.

Diagnostics are metadata-only by design: `describe()` on requests,
responses, mounts, and progress events reports endpoint, Dockerfile,
frontends, counts, and byte lengths — never context bytes, arg values,
secret material, log bytes, or vertex text.

```blood
let request = neotales.docker.buildkit.SolveRequest.new(
        builder, std.bytes.of_str("FROM scratch\n"), "Dockerfile")?
    .with_arg("MODE", "release")
    .with_cache_import(neotales.docker.buildkit.CacheSpec.registry("registry.example/cache"))
    .with_secret(neotales.docker.buildkit.SecretMount.env("api_token", "API_TOKEN"))
    .with_platform("linux/amd64")
    .with_tag("registry.example/app:latest")
// request.describe() contains "context_bytes: 13" and no secret material.
```

## The `BuildKit` service and fixture adapter

`service BuildKit` is the mockable solve boundary. Its one operation that
starts work is `solve(request) -> SolveResponse`; introspection operations
(`builder()`, `recorded_requests()`, `recorded_count()`, `last_events()`,
`capabilities()`) expose what the layer saw. There is deliberately **no
default layer**: a solve must run against an explicitly provided adapter,
which makes accidental daemon access impossible to wire by omission.

`BuildKit.Fixture` is the deterministic adapter (the counterpart of Rust's
`BuildKitAdapterFixture`). A `FixtureConfig` pins an expected builder
(`for_builder` / `with_builder`), queues `SolveResponse`s
(`with_response(s)`, returned in order), and may lower the context limit
(`with_context_limit`). The fixture:

- **records every solve request** (including ones it then rejects) behind
  `recorded_requests()` / `recorded_count()`;
- matches builders by **endpoint only** — a mismatched endpoint fails with
  `BuilderMismatch` and consumes no queued response (labels are
  diagnostics);
- fails oversized contexts with `ContextTooLarge` before consuming a
  response;
- assigns `fixture-NNNNNNNN` solve ids to queued responses that carry no
  id, and remembers the last solve's progress events for `last_events()`;
- fails with `NoResponseConfigured` once the queue is exhausted;
- reports `AdapterCapabilities.fixture()` (solve + status + cancellation;
  no sessions, cache transfer, or h2c).

```blood
let config = neotales.docker.buildkit.FixtureConfig.for_builder(builder)
    .with_response(neotales.docker.buildkit.SolveResponse.completed(
        "", ["registry.example/app:latest"]))
provide { neotales.docker.buildkit.BuildKit.Fixture(config) } {
    let response = neotales.docker.buildkit.BuildKit.solve(request)?
    // response.solve_id == "fixture-00000000"
    // response.image_refs == ["registry.example/app:latest"]
    assert neotales.docker.buildkit.BuildKit.recorded_count() == 1u64
}
```

`SolveResponse.completed/failed/cancelled` build the usual
`Queued → … → terminal` event sequences; `with_event` and `with_metadata`
extend them. `BuildProgressEvent` variants are `Queued`,
`PreparingContext`, `Vertex`, `Log`, `Exporting`, `Completed`, `Failed`,
and `Cancelled` (`is_terminal()` on the last three kinds).

Fixture plans can also come from the versioned JSON format the Rust
adapter uses — `FixtureConfig.from_json(builder, text)` parses
`{"version":1,"statuses":[…]}` with the same phases/fields and the same
validation (exactly one terminal event, at the end; bounded text;
sane progress counts), and `FixtureConfig.from_events(builder, events)`
takes a programmatic plan.

## Differences from the Rust contract

Blood services are synchronous, so a solve returns its full
`SolveResponse` (events included) instead of streaming through a handle;
there is no cancellation handle — a `Cancelled` terminal event is just a
plan outcome. That is the whole transport-shaped surface this slice
intentionally leaves for a future real adapter.

## Limits

- No transport: no BuildKit sessions, gRPC/h2c, cache import/export wire
  behavior, context walking, Dockerfile transfer, exporters, or
  multi-platform execution. The fixture never touches the network, the
  filesystem, or Docker/Buildx configuration.
- A request whose builder endpoint differs from the fixture's pinned
  endpoint never falls back to any other builder.
- Secret bytes live in memory in `SecretMount` values and recorded
  requests; treat fixture recordings as sensitive in tests.

## Tests

```sh
blood test lib/docker/buildkit
blood check lib/docker/buildkit
blood lint lib/docker/buildkit
```

The suite covers endpoint parsing/rejection, builder labels, Dockerfile
path confinement, request fluency/validation/diagnostic safety, mount and
cache validation, event terminality/redaction, capabilities, fixture
recording and queue order, builder mismatch without fallback, context
limits, the checked-in JSON status plan (queued → preparing → solving →
exporting → completed), invalid fixture plans, and unpinned fixtures.
Edge coverage adds transport classification (`BuilderEndpoint.transport()`:
cleartext/TLS TCP and Unix socket) with scheme-case and bracketed-IPv6
normalization, path-bearing network endpoints and percent-escaped Unix
paths, label length (128-byte) and control-character bounds, cache
importer/exporter/mode contracts, `SecretSource.kind_name()` and
secret/SSH mount validation (including `check()` naming the invalid
field), and deterministic replay of failed and cancelled fixture plans
plus exhausted-queue failure.
