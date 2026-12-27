# neotales.test_containers_lite reference

Package `neotales.test_containers_lite` runs containers through the `docker` CLI via `neotales.exec`. It needs no FFI. Compare `neotales.test_containers`, which drives the Engine API directly.

## Entry points

| Function | Purpose |
| --- | --- |
| `ContainerRequest.new(image)` | Start building a request. |
| `.start()` | Spawn `docker run`, apply waits, return a `RunningContainer`. Needs Process, Env, Fs, Net, Clock. |
| `.run_command()` | The exact `neotales.exec.Command` that `start()` would spawn (validates first). |
| `is_available()` | Whether the `docker` CLI and daemon answer. |
| `parse_docker_port_output(output)` / `parse_docker_port_endpoint(output)` | Parse `docker port` output. |

## Requests and running containers

Builders: `name_prefix`, `env`, `label`, `publish(container_port)`, `publish_fixed(host_port, container_port)`, `entrypoint`, `privileged(on)`, `tmpfs(spec)`, `arg`, `args(extra)`, `wait_log(needle, timeout_ms)`, `wait_tcp(container_port, timeout_ms)`, `wait_http(container_port, path, expected_status, timeout_ms)`. Readers: `image()`, `container_ports()`, `redacted_display()`, `run_command_redacted()`.

`RunningContainer`: `id()`, `host()`, `exec(cmd_args)`, `logs()`, `mapped_port(container_port)`, `mapped_endpoint(container_port)`, `stop()`. Helper: `is_valid_container_id(id)`.

Recipes: `postgres_request`, `mysql_request` (with `MysqlOptions`), `redis_request`, `rabbitmq_request`, `nats_request`, `clickhouse_request`, `mssql_request`, `libsql_request`, `floci_request`, `dind_request`, `alpine_cmd_request`.

Errors: `ContainerError.DockerUnavailable`, `StartFailed(message)`, `PortNotMapped(container_port)`, `Timeout(message)`, `ExecFailed(message)`, `InvalidConfig(message)`, with `describe()`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| `docker run -d --rm` lifecycle through the CLI, with the `neotales.test_containers_lite=true` label | Engine API calls (use `neotales.test_containers` for that) |
| Ephemeral (`publish`) and fixed (`publish_fixed`) loopback ports | Binding non-loopback interfaces |
| Env, labels, name prefix, entrypoint, privileged, tmpfs, extra args | Compose files, networks and volume mounts beyond `tmpfs` |
| Readiness waits: log line, TCP connect, HTTP status | Healthcheck waits |
| Service recipes (postgres, mysql, redis, rabbitmq, nats, clickhouse, mssql, libsql, floci, dind, alpine) | Image builds or pulls beyond what `docker run` does implicitly |
| `exec`, `logs`, mapped-port lookup, stop/remove | Copying files into or out of a container |
