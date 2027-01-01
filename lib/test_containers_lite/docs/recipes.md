# neotales.test_containers_lite recipes

Examples use Blood 0.0.30 and the exported API of `neotales.test_containers_lite`. This package shells out to the `docker` CLI through `neotales.exec` (no FFI). Tests live in `src/test_containers_tests.blood`.

## Start a container and exec into it

```blood
test "alpine echo" {
    provide { std.sys.Host } {
        if neotales.test_containers_lite.is_available() {
            let c = neotales.test_containers_lite.alpine_cmd_request(["sleep", "30"]).start()?
            defer c.stop()
            let out = c.exec(["echo", "hello-tcl"])?
            assert out.is_ok()
            assert out.text() == "hello-tcl\n"
        }
    }
}
```

`start()` removes the container again if the start or a readiness wait fails. A successful start is yours to clean up: always `defer c.stop()`.

## Build a request and inspect the argv

```blood
let cmd = neotales.test_containers_lite.ContainerRequest.new("alpine:3.21")
    .name_prefix("tcl-demo")
    .env("GREETING", "hi")
    .label("suite", "smoke")
    .publish(8080u16)
    .publish_fixed(18080u16, 80u16)
    .args(["sleep", "30"])
    .run_command()?
assert cmd.program() == "docker"
assert cmd.get_args() == [
    "run", "-d", "--rm",
    "--label", "neotales.test_containers_lite=true",
    "--name", "tcl-demo",
    "--label", "suite=smoke",
    "--env", "GREETING=hi",
    "--publish", "127.0.0.1::8080",
    "--publish", "127.0.0.1:18080:80",
    "alpine:3.21", "sleep", "30",
]
```

`run_command()` validates the request first and fails `ContainerError.InvalidConfig` for malformed input, before anything is spawned. `run_command_redacted()` and `redacted_display()` produce a display-safe form that never shows secret values. Other builders: `entrypoint(ep)`, `privileged(on)` (calling it with `false` after `true` drops the flag), `tmpfs(spec)`, `arg(a)` (one extra arg), `label(key, value)`, and `name_prefix(prefix)`. Readers: `image()` and `container_ports()`.

## Publish ports

`publish(container_port)` binds `127.0.0.1` with an ephemeral host port, resolved after start with `c.mapped_port(container_port)` or `c.mapped_endpoint(container_port)` (host, port pair). `publish_fixed(host_port, container_port)` binds a chosen host port on loopback. The parsers `parse_docker_port_output(output)` (`Option<u16>`) and `parse_docker_port_endpoint(output)` (`Option<(str, u16)>`) handle `docker port` output and reject malformed or hostname forms.

## Wait for readiness

Chain one wait onto the request before `start()`:

```blood
let req = neotales.test_containers_lite.ContainerRequest.new("postgres:17-alpine")
    .env("POSTGRES_PASSWORD", "secret")
    .publish(5432u16)
    .wait_log("database system is ready to accept connections", 60000u64)
    .wait_tcp(5432u16, 60000u64)
    .wait_http(5432u16, "/health", 200u16, 60000u64)
let c = req.start()?
defer c.stop()
let host_port = c.mapped_port(5432u16)?
```

`wait_log(needle, timeout_ms)`, `wait_tcp(container_port, timeout_ms)`, and `wait_http(container_port, path, expected_status, timeout_ms)` each install a readiness check that fails `ContainerError.Timeout` on budget exhaustion.

## Use a service recipe

```blood
let pg = neotales.test_containers_lite.postgres_request("alice", "secret", "appdb")
let c = pg.start()?
defer c.stop()
let port = c.mapped_port(5432u16)?
```

Recipes: `postgres_request(user, password, db)`, `mysql_request(MysqlOptions { root_password, user, password, db })`, `redis_request()`, `rabbitmq_request()`, `nats_request()`, `clickhouse_request(user, password, db)`, `mssql_request(sa_password)`, `libsql_request()`, `floci_request()`, `dind_request()`, and `alpine_cmd_request(args)`. Each returns a ready `ContainerRequest`; call `.start()` to run it.

## Read logs and clean up

```blood
let logs = c.logs()
let id = c.id()
let host = c.host()
assert is_valid_container_id(id)
c.stop()
```

`RunningContainer.exec(cmd_args)` returns a `neotales.exec.Output` with `is_ok()` and `text()`. `stop()` removes the container (`docker rm -f` semantics through the CLI). Gate live tests with `is_available()` (needs `std.sys.Process`, `std.sys.Env`, `std.sys.Fs`) so Docker-less hosts skip instead of failing.
