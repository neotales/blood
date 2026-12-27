# neotales.docker reference

Package `neotales.docker` modelled on Docker Engine API `v1.47` (`API_VERSION`). All client methods need the `DockerTransport` service and fail with `DockerError` unless noted.

## Transports

| Layer | Notes |
| --- | --- |
| `DockerTransport.Fixture(responses)` | Scripted responses in order; `DockerTransport.recorded()` returns every `DockerRequest` seen. |
| `DockerTransport.Tcp(address)` | TCP with `DEFAULT_TCP_TIMEOUT_MS` (30000 ms). Needs `std.sys.Net`, `std.sys.Clock`. |
| `DockerTransport.TcpTimeout(address, timeout_ms)` | TCP with an explicit overall deadline; `0` selects the default. |
| `DockerTransport.Unix(socket_path)` | Unix socket, `DEFAULT_UDS_TIMEOUT_SEC` (30 s). Needs `UdsSys`; FFI (`allow_ffi: true`). |
| `DockerTransport.UnixWithTimeout(socket_path, timeout_sec)` | Unix socket with an explicit per-operation timeout; use a larger budget for build, pull and wait. |

Responses are capped at `MAX_RESPONSE_BYTES` (16 MiB). Chunked bodies decode with `decode_chunked(bytes)`.

## Client surface

- System: `ping`, `version`, `info`, `system_df`, `events(since, until)`.
- Containers: `list_containers(all)`, `create_container`, `create_container_full`, `inspect_container`, `start_container`, `stop_container(id, seconds)`, `restart_container`, `pause_container`, `unpause_container`, `kill_container`, `remove_container`, `rename_container`, `wait_container`, `container_logs`, `container_logs_with_options`, `attach_container_logs`.
- Exec: `exec_create(id, ExecConfig)`, `exec_start`, `exec_start_demuxed`, `exec_inspect`, `exec_resize`.
- Images: `list_images`, `inspect_image`, `image_exists`, `pull_image`, `pull_image_with_auth`, `push_image`, `tag_image`, `remove_image`, `build_image(tar_context, BuildImageOptions)`.
- Archives: `get_archive(id, path)`, `put_archive(id, path, tar_bytes)`.
- Networks: `list_networks`, `create_network`, `create_network_full`, `remove_network`.
- Volumes: `list_volumes`, `create_volume`, `remove_volume`.
- Prune: `prune_containers`, `prune_images`, `prune_networks`, `prune_volumes`.
- Client construction: `DockerClient.new()`, `DockerClient.with_api_version(api_version)`.

## Models and helpers

`CreateContainerRequest.new(image)` with settable fields (`name`, `command`, `env`, `labels`, `working_dir`, and more), plus `to_json()` and `to_value()`. Related request types: `CreateNetworkRequest.new(name)`, `CreateVolumeRequest.new(name)`, `ExecConfig.new(cmd)`, `ExecStartBody.to_json()`, `BuildImageOptions.new()`, `ContainerLogsOptions`, `LogsOptions`, `RemoveContainerOptions`.

Parsed results include `ContainerSummary`, `ContainerInspect`, `ContainerWaitResult`, `ImageSummary`, `ImageInspect`, `NetworkInfo`, `VolumeInfo`, `SystemInfo`, `SystemVersion`, `SystemDf`, `DockerEvent`, `ExecInspect`, `ExecCreated`, `LogFrame`, `PortBinding`, `ContainerPort` and `PruneResult`. Log streams decode with `decode_log_frames(bytes)` and `demux_docker_stream(raw)`; `LogStream` variants are `Stdin`, `Stdout`, `Stderr` with `byte()` and `name()` accessors. JSON helpers: `parse_json_value(text)`, `parse_json_bytes(body)`, `list_from_value(v, field_name)`, `parse_docker_events_ndjson(body)`.

HTTP helpers: `DockerRequest.get/post/put/delete(path)`, `DockerRequest.new(method, path)`, `with_header`, `with_body`, `with_json`, `with_registry_auth`, `encode`, `to_bytes`, `describe`, `redacted_headers`, `carries_credentials`. Responses: `DockerResponse.text(status, body)`, `DockerResponse.json(status, body)`, `DockerResponse.empty(status)`, `body_text()`, `header(name)`. Query and path helpers: `encode_query(params)`, `path_with_query(path, params)`, `escape_path_segment(segment)`, `parse_response(bytes)`, `parse_response_text(text)`.

Tar helper: `TarBuilder.new()`, `add_file(name, data, mode)`, `add_dir(name, mode)`, `try_add_file`, `try_add_dir`, `finish()`, `to_bytes()`, `len()`, `max_bytes()`, `with_max_bytes(max_bytes)`, `is_valid_tar_entry_path(name)`.

Errors: `DockerError.Http { status, message }`, `Transport { message }`, `Malformed { message }`, `Invalid { message }`, with `describe()` and `status()`. Credential scrubbing: `redact_credentials(text)`, `redact_registry_auth(text)`, `is_credential_header(name)`.

Unix-socket helpers: `is_valid_unix_socket_path(path)`, `is_uds_supported()` (needs `UdsSys`).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Engine API v1.47 selected routes listed above | Swarm endpoints |
| Fixture, TCP and TCP-timeout transports | BuildKit session endpoints |
| Unix-socket transport on Linux and macOS (FFI shim) | Unix-socket transport on Windows (stub reports unsupported) |
| Registry auth encoding and redaction | TLS transport |
| Log frame decoding and demux | SSH transport |
| Tar context building for image builds and archives | Full Engine API coverage beyond the listed routes |
