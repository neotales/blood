# neotales.docker.buildkit recipes

Examples use Blood 0.0.26 and the exported API of `neotales.docker.buildkit`. Tests live in `src/buildkit_tests.blood`.

## Parse a builder endpoint

Accepted forms are explicit TCP, TLS (https), and Unix sockets. Credentials, queries, and fragments are rejected.

```blood
let tcp = neotales.docker.buildkit.BuilderEndpoint.parse("tcp://builder.example:1234")?
assert tcp.requires_h2c()
assert tcp.as_str() == "tcp://builder.example:1234/"
let tls = neotales.docker.buildkit.BuilderEndpoint.parse("https://builder.example:9443")?
assert !tls.requires_h2c()
let unix = neotales.docker.buildkit.BuilderEndpoint.parse("unix:///run/buildkit/buildkitd.sock")?
assert unix.as_str() == "unix:///run/buildkit/buildkitd.sock"
let transport = tls.transport()
```

`BuilderTransport` variants are `CleartextTcp`, `TlsTcp`, and `UnixSocket`. A TCP form without a port fails with `BuildKitError.MissingPort`. Unsupported schemes, credential-bearing endpoints, and malformed Unix paths fail before any selection is made.

## Select a builder

```blood
let builder = neotales.docker.buildkit.BuilderSelection.new(
    "contract-fixture",
    neotales.docker.buildkit.BuilderEndpoint.parse("https://builder.fixture:9443")?)?
assert builder.label() == "contract-fixture"
assert builder.endpoint().as_str() == "https://builder.fixture:9443/"
assert builder.describe() == "contract-fixture (https://builder.fixture:9443/)"
assert builder.endpoint_str() == "https://builder.fixture:9443/"
```

An empty label fails with `BuildKitError.InvalidLabel`.

## Build a solve request

```blood
let request = neotales.docker.buildkit.SolveRequest.new(
        builder, std.bytes.of_str("FROM scratch\n"), "Dockerfile")?
    .with_arg("MODE", "release")
    .with_stage("runtime")
    .with_platform("linux/amd64")
    .with_tag("registry.example/app:latest")
    .with_named_context("deps", "target:base")
    .with_frontend(.Dockerfile)
assert request.validate()
assert request.context_len() == 13u64
request.check()?
```

Fluent builders: `with_arg(name, value)`, `with_stage(stage)`, `with_platform(platform)`, `with_tag(tag)`, `with_pull(on)`, `with_no_cache(on)`, `with_named_context(name, reference)`, `with_frontend(frontend)`, `with_cache_import(spec)`, `with_cache_export(spec)`, `with_secret(mount)`, and `with_ssh(mount)`. `BuildFrontend` variants are `Dockerfile`, `Gateway`, and `Builtin`, parsed with `BuildFrontend.parse(value)` (case-insensitive) and named with `as_str()`.

Dockerfile paths must stay inside the context: `is_valid_dockerfile_path("docker/demo.Dockerfile")` is true, while absolute paths, `..` segments, and backslash forms are rejected. An empty context fails at construction. `describe()` never contains arg values or context bytes. `wipe_context()` and `clear_secrets()` scrub retained material.

## Add cache, secret and SSH mounts

```blood
let cache = neotales.docker.buildkit.CacheSpec.registry("registry.example/cache:latest")
    .with_mode("max")
    .with_attribute("ignore-cache", "true")
assert cache.validate()
let env_mount = neotales.docker.buildkit.SecretMount.env("api_token", "API_TOKEN")
assert env_mount.validate()
let file_mount = neotales.docker.buildkit.SecretMount.file("cert", "secrets/cert.pem").with_required(false)
let byte_mount = neotales.docker.buildkit.SecretMount.bytes("hunter", std.bytes.of_str("hunter2-secret"))
assert !byte_mount.describe().contains("hunter2-secret")
let ssh = neotales.docker.buildkit.SshMount.new("default").with_socket("/run/user/1000/ssh-agent.sock")
assert ssh.validate()
```

`CacheSpec.new(importer, exporter, cache_ref)` builds a cache spec directly; `CacheSpec.validate()` rejects empty specs and unknown modes. `SecretMount.wipe()` clears inline bytes. `SecretSource` variants are `EnvName`, `FilePath`, and `InlineBytes`, named with `kind_name()`.

## Solve against the fixture

```blood
test "fixture solve" {
    let config = neotales.docker.buildkit.FixtureConfig.for_builder(builder)
        .with_response(neotales.docker.buildkit.SolveResponse.completed("ok-id", ["registry.example/app:latest"]))
    provide { neotales.docker.buildkit.BuildKit.Fixture(config) } {
        let response = neotales.docker.buildkit.solve(request)?
        assert response.is_terminal()
        assert neotales.docker.buildkit.recorded_count() == 1u64
        assert neotales.docker.buildkit.recorded_requests()[0u64].dockerfile == "Dockerfile"
        assert neotales.docker.buildkit.capabilities().solve
        let selected = neotales.docker.buildkit.builder_selection()
        assert selected != .None
    }
}
```

`AdapterCapabilities` fields are `solve`, `status`, `cancellation`, `sessions`, `cache_import_export`, and `h2c` (the last three are false for the fixture); the `with_solve`, `with_status`, and `with_cancellation` builders set them. Scripted responses come from `SolveResponse.completed(id, image_refs)`, `SolveResponse.failed(id, code, message)`, and `SolveResponse.cancelled(id)`, each optionally extended with `with_event(event)` and `with_metadata(name, value)`.

## Script progress events and JSON fixtures

```blood
let from_events = neotales.docker.buildkit.FixtureConfig.from_events(
    builder,
    [.Queued, .Vertex { vertex: "load", current: 0u64, total: .None }, .Cancelled])
let from_json = neotales.docker.buildkit.FixtureConfig.from_json(
    builder,
    r#"{"version":1,"statuses":[{"phase":"completed","image_refs":["x/y:latest"]}]}"#)?
let config = neotales.docker.buildkit.FixtureConfig.new()
    .with_builder(builder)
    .with_context_limit(1048576u64)?
let built = neotales.docker.buildkit.fixture_config_from_json(builder, fixture_text)?
assert built.builder() != .None
```

`BuildProgressEvent` variants include `Queued`, `PreparingContext { context_bytes }`, `Vertex { vertex, current, total }`, `Log { vertex, data }`, `Exporting { image_ref }`, `Completed { image_refs }`, and `Cancelled`; `is_terminal()` and `describe()` classify them. `last_events()` returns the events of the most recent fixture solve. A fixture whose events have no terminal phase (or two terminals) is rejected. `AdapterCapabilities.fixture()` and `AdapterCapabilities.none()` describe what an adapter can do; `capabilities()` reads the active layer.
