# neotales.test_containers_lite (Blood)

Spin up real, ephemeral Docker containers (`postgres`, `mysql`,
`mssql`, `libsql`, `clickhouse`, `docker:dind`, `alpine`, `openssh`,
anything else) for integration tests, by driving
the `docker` CLI through `neotales.exec.Command`. No daemon library,
no shell: every operation is an argv built and run the same way, with
deterministic cleanup and graceful skipping on hosts where Docker is
unavailable (for example macOS/Windows CI runners).

This is an internal testing package: it exists so the rest of
`neotales/blood` can integration-test against real services without
each package hand-rolling `docker run` invocations, port bookkeeping,
readiness polling, and (the part everyone gets wrong) cleanup.

## Install

This package lives at `lib/test_containers_lite` in the
`neotales/blood` workspace. Consume it from another Blood package with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/test_containers_lite
```

`package.blood` depends only on `neotales.exec`. Execution needs the
usual host services; provide them at the root of your test:

```blood
provide { std.sys.Host } { ... }
```

All symbols live in the `neotales.test_containers_lite` namespace.

## Examples

### 1. Gate on availability — skip cleanly without Docker

`is_available()` checks that `docker` is on `PATH`
(`neotales.exec.which`) and that `docker info` answers. It never
fails or panics, so tests wrap their live bodies in it:

```blood
test "needs docker" {
    provide { std.sys.Host } {
        if neotales.test_containers_lite.is_available() {
            // live container assertions here
        }
    }
}
```

### 2. Start a container, use it, and clean up with `defer`

`stop()` force-removes the container and ignores every failure, so
it is safe in `defer c.stop()` — including a second `stop()` after
an explicit one. `exec` returns a `neotales.exec.Output`; like
`Command.output`, a non-zero exit is data (`code`/`is_ok()`), not a
failure. Only a failure to run `docker` at all fails `ExecFailed`.

```blood
test "alpine echo" {
    provide { std.sys.Host } {
        if neotales.test_containers_lite.is_available() {
            let c = neotales.test_containers_lite.alpine_cmd_request(["sleep", "30"]).start()?
            defer c.stop()
            let out = c.exec(["echo", "hello-tcl"])?
            assert out.is_ok()
            assert out.text() == "hello-tcl\n"
            c.stop()
            assert !c.exec(["echo", "hello-tcl"])?.is_ok()
        }
    }
}
```

### 3. Ephemeral ports never collide

`publish(port)` publishes on `127.0.0.1` with **no** host port, so
the kernel assigns a free one per run — parallel runs of the same
test cannot fight over `5432`. Resolve the chosen port live with
`mapped_port` (backed by `docker port <id> <port>/tcp`):

```blood
pub fn pg_port() -> u16 needs { std.sys.Process, std.sys.Env, std.sys.Fs, std.sys.Net, std.sys.Clock } fails { neotales.test_containers_lite.ContainerError } {
    let c = neotales.test_containers_lite.postgres_request("alice", "secret", "appdb").start()?
    defer c.stop()
    c.mapped_port(5432u16)?
}
```

`publish_fixed(host, container)` is there for the rare test that
genuinely needs a known host port.

### 4. Readiness waits, and failed starts never leak

`wait_log` polls `docker logs` and `wait_tcp` polls a real TCP
connect to the mapped port, every 100 ms, until ready or out of
budget. Crucially, `start()` force-removes the container before
failing on a readiness timeout, so a half-started Postgres never
leaks. The built-in recipes encode sensible waits (30 s):

- `postgres_request(user, password, db)` — `postgres:17-alpine`,
  `POSTGRES_USER`/`POSTGRES_PASSWORD`/`POSTGRES_DB`, ephemeral 5432,
  waits for *"database system is ready to accept connections"* in
  the log, then for TCP 5432.
- `dind_request()` — `docker:27-dind`, privileged,
  `DOCKER_TLS_CERTDIR=""`, ephemeral 2375, TCP wait.
- `alpine_cmd_request(args)` — `alpine:3.21` running `args`.
- `mysql_request(root_password, user, password, db)` — `mysql:8.4`,
  `MYSQL_ROOT_PASSWORD`/`MYSQL_USER`/`MYSQL_PASSWORD`/`MYSQL_DATABASE`,
  ephemeral 3306, waits for *"ready for connections"* in the log,
  then for TCP 3306.
- `mssql_request(sa_password)` —
  `mcr.microsoft.com/mssql/server:2022-latest` (Express edition),
  `ACCEPT_EULA=Y`/`MSSQL_SA_PASSWORD`/`MSSQL_PID=Express`,
  ephemeral 1433, waits for *"SQL Server is now ready for client
  connections"* in the log, then for TCP 1433.
- `libsql_request()` — `ghcr.io/tursodatabase/libsql-server:latest`,
  ephemeral 8080, TCP wait.
- `clickhouse_request(user, password, db)` —
  `clickhouse/clickhouse-server:24.8-alpine`,
  `CLICKHOUSE_USER`/`CLICKHOUSE_PASSWORD`/`CLICKHOUSE_DB` (plus
  `CLICKHOUSE_DEFAULT_ACCESS_MANAGEMENT=1`), ephemeral 8123
  (the HTTP interface), TCP wait.

### 5. Build the argv without Docker — `run_command()`

`run_command()` is pure: it validates the request and renders the
exact `docker run -d --rm ...` argv, needing no daemon and no
services. That is how the package's own always-on tests pin the
builder's behaviour on every OS:

```blood
let cmd = neotales.test_containers_lite.ContainerRequest.new("alpine:3.21")
    .name_prefix("tcl-demo")
    .env("GREETING", "hi")
    .publish(8080u16)
    .args(["sleep", "30"])
    .run_command()?
assert cmd.program() == "docker"
assert cmd.get_args().contains("127.0.0.1::8080")
```

Malformed requests fail `InvalidConfig` from `run_command` before
anything is built or started: empty image, whitespace or a leading
`-` in the image, empty/`=`-less env or label keys, port `0`, the
same container port published twice, empty entrypoint/tmpfs specs,
and zero wait budgets.

### 6. Custom containers

Every builder step consumes and returns the request, so they chain.
Every container is labelled `neotales.test_containers_lite=true`,
so leftovers from a killed test run are findable (and removable)
with `docker ps --filter label=neotales.test_containers_lite=true`.

```blood
let c = neotales.test_containers_lite.ContainerRequest.new("openssh-server")
    .name_prefix("tcl-ssh")
    .env("ROOT_PASSWORD", "hunter2")
    .tmpfs("/run")
    .label("suite", "ssh")
    .publish(2222u16)
    .wait_tcp(2222u16, 15000u64)
    .start()?
defer c.stop()
let host_port = c.mapped_port(2222u16)?
```

One naming nuance: `run_command()` uses `name_prefix` verbatim, but
`start()` appends a clock-derived suffix (now nanoseconds) to the
name — or invents `test-containers-lite-<stamp>` when no prefix was
given — so concurrent runs of the same recipe never collide on the
daemon. Capture the id from `RunningContainer.id()`; never guess it.

## API overview

- **Errors** (`error.blood`): `ContainerError` — `DockerUnavailable`,
  `StartFailed`, `PortNotMapped(u16)`, `Timeout`, `ExecFailed`,
  `InvalidConfig`; `describe()` renders a one-line summary.
  `is_available()` is the Docker probe described above.
- **`ContainerRequest`** (`request.blood`): fluent builder —
  `new(image)`, `name_prefix`, `env`, `publish` (ephemeral loopback),
  `publish_fixed`, `arg`/`args` (container command),
  `entrypoint`, `privileged`, `tmpfs`, `label`, `wait_tcp`,
  `wait_log`; getters `image()` and `container_ports()`; and the pure
  `run_command()` argv builder. `parse_docker_port_output(text)`
  turns `docker port` output (`127.0.0.1:49152`, or the two-line
  IPv4+IPv6 form) into a host port.
- **`RunningContainer`** (`running.blood`): `id()`, `host()` (always
  `"127.0.0.1"`), `mapped_port(container_port)` (live `docker port`
  resolution), `exec(args)` (`docker exec`, non-zero exit is data),
  `logs()` (`docker logs` as lossy text), and the idempotent
  `stop()` (`docker rm -f`, errors ignored).
- **Recipes** (`recipes.blood`): `postgres_request`, `dind_request`,
  `alpine_cmd_request`, `mysql_request`, `mssql_request`,
  `libsql_request`, `clickhouse_request` as above.

All live operations take
`needs { std.sys.Process, std.sys.Env, std.sys.Fs }` (plus
`std.sys.Net`/`std.sys.Clock` for the readiness polls in `start`),
which `provide { std.sys.Host }` satisfies in one layer.

## Develop

```sh
blood test lib/test_containers_lite
blood check lib/test_containers_lite
blood lint lib/test_containers_lite
```

The pure builder/parser/recipe tests run everywhere. The one live
test (`live alpine container exec and cleanup`) starts a real
`alpine:3.21` container when Docker is available — the first run
pulls the image — asserts `exec` output byte-for-byte, verifies a
mapped ephemeral port, and confirms the container is gone after
cleanup. On a Docker-less host it passes by skipping its live body.
