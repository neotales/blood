# neotales.test_containers reference

Package `neotales.test_containers` drives `neotales.docker` (Engine API) only, never the Docker CLI. External consumers need `Dep { name: "neotales.test_containers", allow_ffi: true }` plus `neotales.docker` with `allow_ffi: true` for the Unix transport.

## Entry points

| Function | Purpose |
| --- | --- |
| `start(request)` | Create, start, map ports and run waits for a `ContainerRequest`. Needs `DockerTransport`, `std.sys.Net`, `std.sys.Clock`. |
| `start_with_host(request, host)` | Same, against an explicit host. |
| `is_available()` | Ping the resolved daemon. Needs `UdsSys`, `std.sys.Net`, `std.sys.Env`, `std.sys.Clock`. |
| `resolve_docker_host()` | Resolve `DOCKER_HOST` to `Option<DockerHostEndpoint>`. Needs `std.sys.Env`. |

## Requests

`ContainerRequest.new(image)` and `from_image(GenericImage)`, fluent builders `with_cmd`, `with_entrypoint`, `with_env_var`, `with_label`, `with_exposed_port`, `with_mapped_port(host_port, container_port)`, `with_container_name`, `with_network`, `with_user`, `with_privileged`, `with_shm_size`, `with_pull_policy`, `with_startup_timeout_ms`, `with_wait_for`, `with_mount`, `with_copy_to`; readers `image()`, `pull_policy()`, `startup_timeout_ms()`, `to_create_request()`.

`GenericImage.new(name, tag)` with `with_cmd`, `with_entrypoint`, `with_env_var`, `with_exposed_port`, `with_wait_for`, `reference()`, `into_request()`. `Mount.bind_mount`, `volume_mount`, `tmpfs_mount`, `with_read_only`, `with_options`, `source()`, `target()`, `is_tmpfs()`, `to_bind_spec()`. `CopyToContainer.data(bytes, target_path)`, `with_mode(mode)`, `bytes()`, `target_path()`, `mode()`. `PullPolicy.Always`, `IfNotPresent`, `Never`.

Recipes in `modules.blood`: `alpine(cmd)`, `postgres(user, password, db)`, `mysql(MysqlOptions)`, `redis()`, `rabbitmq()`, `nats()`, `clickhouse(user, password, db)`, `mssql(sa_password)`, `libsql()`, `floci()`, `dind()`.

## Waits and results

`WaitFor.Nothing`, `MessageOnStdout { message, timeout_ms }`, `MessageOnStderr`, `MessageOnEitherStd`, `Healthcheck { timeout_ms }`, `Http { port, path, expected_status, timeout_ms }`, `Tcp { port, timeout_ms }`, `Duration { millis }`, `Exit { expected_code, timeout_ms }`. Waits poll in declaration order after start.

`Container`: `id()`, `image()`, `get_host()`, `ports()` (`Map<u16, u16>`), `get_host_port_ipv4(container_port)`, `is_running()`, `exit_code()` (`Option<i64>`), `exec(ExecCommand)`, `stdout_to_vec()`, `stderr_to_vec()`, `logs_text()`, `stop()`, `rm()`, `stop_and_rm()`. `ExecCommand.new(cmd)`, `with_user`, `with_working_dir`, `args()`, `user()`, `working_dir()`. `ExecResult.new(exit_code, stdout, stderr)`, `stdout_text()`, `stderr_text()`.

Errors: `TestcontainersError.Docker { message }`, `WaitTimeout { strategy, timeout_ms, logs_tail }`, `PortNotMapped { container_port }`, `ContainerExited` variants, and `InvalidConfig` for rejected requests, with `describe()`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Engine API driven lifecycle (pull policy, create, start, waits, exec, logs, stop, remove) | Docker CLI usage (this package never spawns `docker`) |
| Unix socket and TCP daemon endpoints from `DOCKER_HOST` | TLS daemon endpoints |
| Recipes for postgres, mysql, redis, rabbitmq, nats, clickhouse, mssql, libsql, floci, dind and alpine | Compose files (see `neotales.docker.compose` for parsing only) |
| Ephemeral and fixed mapped ports, env, labels, mounts, copy-in, networks, users, privileged mode | Kubernetes or remote orchestrators |
| Readiness waits: log message, healthcheck, HTTP, TCP, duration, exit | Swarm services |
