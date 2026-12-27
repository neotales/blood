# neotales.docker.buildkit reference

Package `neotales.docker.buildkit` is a contract boundary, not a daemon client. It validates builder endpoints and solve requests, and replays them through a recording fixture service (`BuildKit.Fixture`).

## Service surface

`solve(request)` (needs `BuildKit`, fails `BuildKitError`), `builder_selection()`, `capabilities()`, `recorded_requests()`, `recorded_count()`, `last_events()`. The only layer is `BuildKit.Fixture(config)` built from `FixtureConfig`.

## Endpoints and selection

`BuilderEndpoint.parse(value)`, `as_str()`, `requires_h2c()`, `transport()` returning `BuilderTransport.CleartextTcp`, `TlsTcp`, or `UnixSocket`. `BuilderSelection.new(label, endpoint)`, `label()`, `endpoint()`, `endpoint_str()`, `describe()`.

## Solve requests

`SolveRequest.new(builder, context, dockerfile)` with fluent `with_arg`, `with_stage`, `with_platform`, `with_tag`, `with_pull`, `with_no_cache`, `with_named_context`, `with_frontend`, `with_cache_import`, `with_cache_export`, `with_secret`, `with_ssh`; checks `validate()`, `check()` (fails `BuildKitError`), `context_len()`, `describe()`, `wipe_context()`, `clear_secrets()`. `BuildFrontend.Dockerfile`, `.Gateway`, `.Builtin` with `parse(value)` and `as_str()`.

`CacheSpec.new(importer, exporter, cache_ref)`, `CacheSpec.registry(cache_ref)`, `with_mode(mode)`, `with_attribute(name, value)`, `validate()`. `SecretMount.env(id, env_name)`, `SecretMount.file(id, path)`, `SecretMount.bytes(id, data)`, `with_required(required)`, `validate()`, `describe()`, `wipe()`; `SecretSource.EnvName`, `.FilePath`, `.InlineBytes` with `kind_name()`. `SshMount.new(id)`, `with_socket(socket_path)`, `with_required(required)`, `validate()`, `describe()`.

Responses: `SolveResponse.completed(solve_id, image_refs)`, `failed(solve_id, code, message)`, `cancelled(solve_id)`, `with_event(event)`, `with_metadata(name, value)`, `describe()`, `is_terminal()`. Events: `BuildProgressEvent.Queued`, `PreparingContext`, `Vertex`, `Log`, `Exporting`, `Completed`, `Cancelled` with `describe()` and `is_terminal()`.

Fixture construction: `FixtureConfig.new()`, `for_builder(builder)`, `from_events(builder, events)`, `from_json(builder, text)`, `with_builder(builder)`, `with_response(response)`, `with_responses(responses)`, `with_context_limit(maximum)`, plus `builder()`, `responses()`, `context_limit()`. `fixture_config_from_json(builder, text)` is the free-function form. `AdapterCapabilities.fixture()`, `none()`, `with_solve(value)`, `with_status(value)`, `with_cancellation(value)`. Helpers: `is_valid_dockerfile_path(path)`, `wipe_bytes(bytes)`.

Errors: `BuildKitError` variants include `InvalidEndpoint`, `UnsupportedScheme(scheme)`, `MissingHost`, `MissingPort`, `InvalidUnixPath`, `EndpointCredentials`, `EndpointQueryOrFragment`, `InvalidLabel`, `EmptyContext`, `ContextTooLarge { .. }`, `InvalidDockerfilePath`, `BuilderMismatch { .. }`, `InvalidRequest(message)`, `InvalidCacheSpec`, `InvalidSecretMount`, `InvalidSshMount`, `InvalidFixture(message)`, `NoResponseConfigured`, `UnsupportedFeature(name)`, `Transport`, `Protocol`, `PrematureClosure`, reported through `message()`. Messages never echo context bytes, secrets, or raw endpoint input.

Limits: `MAX_BUILD_CONTEXT_BYTES` (64 MiB), `MAX_DOCKERFILE_PATH_BYTES` (4096), `MAX_BUILDER_LABEL_BYTES` (128), `MAX_FIXTURE_BYTES` (1 MiB), `MAX_RECORDED_REQUESTS` (256), `MAX_RECORDED_CONTEXT_BYTES` (64 MiB), `MAX_SOLVE_REQUEST_ITEMS` (1024), `MAX_SOLVE_ID_BYTES` (128), `MAX_CACHE_REF_BYTES` (1024), `MAX_CACHE_ATTRIBUTES` (64), `FIXTURE_FORMAT_VERSION` (1).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Endpoint parsing for cleartext TCP, TLS TCP and Unix forms | Any real daemon connection or gRPC session |
| Builder selection validation and safe descriptions | SSH or TLS transport to a builder |
| Solve request construction and validation (args, tags, platforms, stages, named contexts, frontends) | LLB execution; the `Gateway` frontend is a validated selection only |
| Cache, secret and SSH mount validation with secret-safe descriptions | Reading secret files or the environment at solve time |
| Fixture service: scripted responses, progress events, recorded requests | Status streaming from a live builder |
