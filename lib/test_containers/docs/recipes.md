# neotales.test_containers recipes

Examples use Blood 0.0.29 and the exported API of `neotales.test_containers`. `start` needs a `neotales.docker.DockerTransport` (plus `std.sys.Net` and `std.sys.Clock`); the live tests provide `DockerTransport.Unix` from `DOCKER_HOST` resolution. Tests live in `src/test_containers_tests.blood` and `src/test_containers_live_tests.blood`.

## Start an Alpine container and exec into it

```blood
pub fn alpine_body() -> () needs { neotales.docker.DockerTransport, std.sys.Net, std.sys.Clock } fails { TestcontainersError } {
    let req = ContainerRequest.new("alpine:3.21")
        .with_cmd(["sh", "-c", "echo ready-alpine && sleep 30"])
        .with_wait_for(.MessageOnStdout { message: "ready-alpine", timeout_ms: 15000u64 })
    let c = start(req)?
    defer c.stop_and_rm()
    assert !c.id().is_empty()
    let result = c.exec(ExecCommand.new(["echo", "from-exec"]))?
    assert result.exit_code == 0i64
    assert result.stdout_text().contains("from-exec")
    c.stop_and_rm()
}
```

These names are unqualified inside the package namespace; external code qualifies them, for example `neotales.test_containers.ContainerRequest.new(...)` and `neotales.test_containers.start(req)?` as used in the README. Note that `defer c.stop_and_rm()` plus an explicit trailing `c.stop_and_rm()` is the pattern the live tests use.

## Wait for process exit

```blood
pub fn exit_body() -> () needs { neotales.docker.DockerTransport, std.sys.Net, std.sys.Clock } fails { TestcontainersError } {
    let req = ContainerRequest.new("alpine:3.21")
        .with_cmd(["sh", "-c", "echo bye && exit 0"])
        .with_wait_for(.Exit { expected_code: .Some(0i64), timeout_ms: 15000u64 })
    let c = start(req)?
    defer c.stop_and_rm()
    assert c.exit_code()? == .Some(0i64)
    assert !c.is_running()?
    c.stop_and_rm()
}
```

## Use a service recipe over TCP

```blood
pub fn redis_body() -> () needs { neotales.docker.DockerTransport, std.sys.Net, std.sys.Clock } fails { TestcontainersError } {
    let c = start(redis())?
    defer c.stop_and_rm()
    let host_port = c.get_host_port_ipv4(6379u16)?
    assert host_port != 0u16
    c.stop_and_rm()
}
```

Recipes: `alpine(cmd)`, `postgres(user, password, db)`, `mysql(MysqlOptions { root_password, user, password, db })`, `redis()`, `rabbitmq()`, `nats()`, `clickhouse(user, password, db)`, `mssql(sa_password)`, `libsql()`, `floci()`, and `dind()`. Each recipe publishes an ephemeral loopback port and installs a readiness wait; check the recipe source for the exact image and wait strategy before relying on them.

## Customize a request

```blood
let req = neotales.test_containers.ContainerRequest.new("alpine:3.21")
    .with_env_var("MODE", "test")
    .with_label("suite", "smoke")
    .with_exposed_port(8080u16)
    .with_mapped_port(18080u16, 80u16)
    .with_user("nobody")
    .with_privileged(false)
    .with_shm_size(67108864i64)
    .with_pull_policy(.IfNotPresent)
    .with_startup_timeout_ms(30000u64)
    .with_mount(neotales.test_containers.Mount.volume_mount("data", "/data"))
let copy = neotales.test_containers.CopyToContainer.data(std.bytes.of_str("hello"), "/tmp/hello.txt").with_mode(420u64)
```

More builders: `with_container_name(name)`, `with_entrypoint(args)`, `with_cmd(args)`, `with_network(name)`, `with_copy_to(copy)`, `with_wait_for(wait)`. `ContainerRequest.from_image(GenericImage.new(name, tag)...)` converts a `GenericImage` (which itself offers `with_cmd`, `with_entrypoint`, `with_env_var`, `with_exposed_port`, `with_wait_for`, `reference()`, `into_request()`). `request.to_create_request()` shows the equivalent `neotales.docker.CreateContainerRequest`; `request.image()`, `request.pull_policy()`, and `request.startup_timeout_ms()` read back builder state.

`PullPolicy` variants: `Always`, `IfNotPresent` (default), `Never`. `WaitFor` variants: `Nothing`, `MessageOnStdout`, `MessageOnStderr`, `MessageOnEitherStd`, `Healthcheck`, `Http { port, path, expected_status, timeout_ms }`, `Tcp { port, timeout_ms }`, `Duration { millis }`, `Exit { expected_code, timeout_ms }`. A timed wait that exhausts its budget fails `TestcontainersError.WaitTimeout` with a scrubbed log tail; a container exiting during a wait fails with the exited variant.

Mounts: `Mount.bind_mount(source, target)`, `Mount.volume_mount(source, target)`, `Mount.tmpfs_mount(target)`, with `with_read_only(on)` and `with_options(options)` modifiers, read back through `source()`, `target()`, `is_tmpfs()`, and `to_bind_spec()`. Mounts containing `:` or NUL in source, target, or options are rejected by `start` as `InvalidConfig` before anything reaches the daemon.

## Read container state

```blood
let id = container.id()
let image = container.image()
let host = container.get_host()
let ports = container.ports()
assert container.is_running()?
let out = container.stdout_to_vec()?
let err = container.stderr_to_vec()?
let logs = container.logs_text()?
```

`Container.exec(command)` returns `ExecResult` (`exit_code`, `stdout_text()`, `stderr_text()`, built with `ExecResult.new(exit_code, stdout, stderr)`). `ExecCommand.new(args)` accepts `with_user(user)` and `with_working_dir(dir)`, read back with `args()`, `user()`, and `working_dir()`. Teardown: `stop()`, `rm()`, `stop_and_rm()`. `get_host_port_ipv4(container_port)` fails `TestcontainersError.PortNotMapped` when no host binding exists.

## Resolve the daemon endpoint

```blood
let endpoint = neotales.test_containers.resolve_docker_host()
let available = neotales.test_containers.is_available()
```

`resolve_docker_host()` maps `DOCKER_HOST`: `tcp://address` to `DockerHostEndpoint.Tcp`, `unix://path` to `.Unix`, unset or empty to the default socket `/var/run/docker.sock`, and anything unrecognised to `.None`. `is_available()` pings the daemon and never spawns the Docker CLI; gate live tests on it and still make one unconditional assertion first, as the live tests do. `start_with_host(request, host)` starts against an explicit host instead of the resolved endpoint.
