# neotales.test_containers (Blood)

Ephemeral Docker containers for integration tests, driven entirely
through the **Docker Engine API** (`neotales.docker`'s
`DockerClient` over a provided `DockerTransport`) — never the
`docker` CLI. This is the typed, API-native sibling of
[`neotales.test_containers_lite`](../test_containers_lite/README.md):
same ephemeral-loopback port discipline and the same "a failed
start never leaks a container" rule, but every operation is an
HTTP call instead of a `docker run` argv, so it works anywhere a
daemon socket or TCP endpoint answers — and its request building
is testable against a scripted transport with no daemon at all.

## Install

This package lives at `lib/test_containers` in the
`neotales/blood` workspace. Consume it from another Blood package
with:

```toml
deps: [
    Dep { name: "neotales.test_containers" },
    Dep { name: "neotales.docker", allow_ffi: true },
]
```

(`neotales.test_containers` is the dependency you actually call;
the `allow_ffi` on the `neotales.docker` dependency is for its
Unix-socket C shim. `neotales.test_containers` itself declares the
matching FFI symbols (`blood_docker_uds_*`) so `is_available()`
may provide the Unix transport — external consumers do not need
`allow_ffi` on the `neotales.test_containers` dep.) All symbols
live in the `neotales.test_containers` namespace.

Wiring: provide the host services plus one transport at the root
of the test —

```blood
provide { std.sys.Host } {
    provide { neotales.docker.UdsSys } {
        provide { neotales.docker.DockerTransport.Unix("/var/run/docker.sock") } {
            // start containers here
        }
    }
}
```

— or a TCP daemon with `DockerTransport.Tcp("127.0.0.1:2375")`
(and no `UdsSys`).

## Quick start

```blood
test "postgres round trip" {
    provide { std.sys.Host } {
        provide { neotales.docker.UdsSys } {
            if neotales.test_containers.is_available() {
                // Provide the transport matching DOCKER_HOST
                // (the same resolution is_available() used), so
                // rootless/remote daemons are dialled correctly.
                match neotales.test_containers.resolve_docker_host() {
                    .Some(.Unix { path }) => {
                        provide { neotales.docker.DockerTransport.Unix(path) } {
                            let c = neotales.test_containers.start(
                                neotales.test_containers.postgres("alice", "secret", "appdb"))?
                            defer c.stop_and_rm()
                            let port = c.get_host_port_ipv4(5432u16)?
                            // ... talk Postgres to 127.0.0.1:port ...
                        }
                    }
                    .Some(.Tcp { address }) => {
                        provide { neotales.docker.DockerTransport.Tcp(address) } {
                            let c = neotales.test_containers.start(
                                neotales.test_containers.postgres("alice", "secret", "appdb"))?
                            defer c.stop_and_rm()
                            let port = c.get_host_port_ipv4(5432u16)?
                            // ... talk Postgres to 127.0.0.1:port ...
                        }
                    }
                    .None => (),
                }
            }
        }
    }
}
```

### Compared with `test_containers_lite`

| | `test_containers_lite` | `neotales.test_containers` (this package) |
| --- | --- | --- |
| Mechanism | `docker` CLI argv via `neotales.exec` | Engine API HTTP via `neotales.docker` (`DockerTransport`) |
| Needs on the host | `docker` CLI on PATH | a reachable daemon socket/TCP endpoint; no CLI |
| Building a request | `ContainerRequest.new(image).env(...).publish(...)` → `run_command()` renders argv | `ContainerRequest.new(image).with_env_var(...).with_exposed_port(...)` → `to_create_request()` renders the JSON payload |
| Readiness | `wait_log` / `wait_tcp` | the `WaitFor` strategies below, polled in order |
| Ports | `mapped_port` (live `docker port` lookup) | `get_host_port_ipv4` / `ports()` (captured from inspect at start) |
| Exec | `exec(args)` → `neotales.exec.Output` | `exec(ExecCommand)` → `ExecResult` (demultiplexed stdout/stderr + exit code) |
| Cleanup | `stop()` (`docker rm -f`) | `stop()` / `rm()` / `stop_and_rm()`, all idempotent |
| Recipes | `postgres_request`, `dind_request`, `alpine_cmd_request`, … | `postgres`, `mysql`, `mssql`, `redis`, `nats`, `rabbitmq`, `libsql`, `clickhouse`, `floci`, `dind`, `alpine` |

Reach for `test_containers_lite` when a test specifically wants
the CLI's behaviour; reach for this package everywhere the API
will do — it needs no CLI binary and its unit tests need no
daemon (`DockerTransport.Fixture`).

## Building requests

`ContainerRequest` is an owned, fluent builder (each `with_*`
consumes and returns it). Nothing touches Docker until `start`:

```blood
let req = neotales.test_containers.ContainerRequest.new("alpine:3.21")
    .with_container_name("tc-demo")
    .with_exposed_port(8080u16)                 // ephemeral 127.0.0.1:0
    .with_mapped_port(18080u16, 80u16)          // fixed 127.0.0.1:18080
    .with_env_var("MODE", "test")
    .with_cmd(["sleep", "30"])
    .with_entrypoint(["/bin/sh"])
    .with_label("suite", "tc")
    .with_user("root")
    .with_privileged(false)
    .with_shm_size(67108864i64)
    .with_network("appnet")
    .with_wait_for(.MessageOnStdout { message: "ready", timeout_ms: 15000u64 })
    .with_pull_policy(.IfNotPresent)            // Always | IfNotPresent | Never
    .with_startup_timeout_ms(30000u64)          // overall wait-sequence budget (see below)
let create = req.to_create_request()            // pure: neotales.docker.CreateContainerRequest
```

`start` validates the whole request (`validate_request`, before
any wire traffic) and fails `InvalidConfig` on: empty or
whitespace/`-`-leading image refs; explicit names outside
`[a-zA-Z0-9_.-]`; env/label keys that are empty or contain `=` or
whitespace; zero or duplicate ports; negative `shm_size`; mount
sources/targets/options containing `:` (bind-spec smuggling) or
targets that are empty/relative; copy targets that are empty,
contain a `..` segment, or carry modes above
`0o7777777`; empty `Message*` needles; zero `Tcp`/`Http` wait
ports; HTTP statuses outside `100..=599`; HTTP paths not starting
with `/` or containing whitespace/controls/`#`; and `Duration`
values beyond the `std.time.millis` range. `with_startup_timeout_ms`
is enforced by `start`: each wait's timeout is clamped to the
remaining overall budget (measured from just after the container
starts), so the wait sequence as a whole never outlives it; `0`
means no overall budget.

`to_create_request()` is pure and unit-testable: exposed ports
become `ExposedPorts` plus a `127.0.0.1:0` `PortBindings` entry
(the daemon picks the host port), fixed ports bind
`127.0.0.1:<host_port>`, mounts become `Binds`/`Tmpfs`, and so
on. In JSON:

```json
{
  "Image": "alpine:3.21",
  "ExposedPorts": { "8080/tcp": {} },
  "HostConfig": {
    "PortBindings": { "8080/tcp": [{ "HostIp": "127.0.0.1", "HostPort": "0" }] },
    "Binds": ["/host/app:/app:ro"],
    "Tmpfs": { "/run": "rw,noexec" },
    "NetworkMode": "appnet",
    "ShmSize": 67108864
  }
}
```

### `GenericImage`

For the "image plus its usual configuration" shape (the
testcontainers-go `GenericContainer` idiom):

```blood
let img = neotales.test_containers.GenericImage.new("myapp", "1.2")
    .with_exposed_port(8080u16)
    .with_env_var("MODE", "test")
    .with_cmd(["serve"])
    .with_wait_for(.Tcp { port: 8080u16, timeout_ms: 30000u64 })
let req = img.into_request()   // or ContainerRequest.from_image(img)
```

### Mounts

```blood
Mount.bind_mount("/host/app", "/app")                       // /host/app:/app
Mount.bind_mount("/host/app", "/app").with_read_only(true)  // …:/app:ro
Mount.volume_mount("data", "/data")                         // data:/data
Mount.tmpfs_mount("/run").with_options("rw,noexec")         // Tmpfs {"/run": "rw,noexec"}
```

`req.with_mount(...)` adds one per call.

### Copying files in

`with_copy_to` copies bytes into the container after create and
before start, as a tar archive (`TarBuilder` +
`PUT /containers/{id}/archive`):

```blood
.with_copy_to(
    neotales.test_containers.CopyToContainer
        .data(std.bytes.of_str("cfg"), "/app/config.txt")
        .with_mode(420u64))   // 0o644; default
```

The destination is the full in-container file path; the tar entry
is its basename and the archive path parameter is its directory.
Special cases: a target ending in `/` is a directory — the entry
keeps the default name `file` under it (`"/app/"` → dir `/app`,
entry `file`); a bare name with no slash yields dir `/`
(`"cfg.txt"` → `("/", "cfg.txt")`). Empty targets and `..`
segments are rejected by `start` validation.

## Readiness: `WaitFor`

Strategies run in declaration order after start. Every timed
strategy fails `WaitTimeout` when its budget runs out and
`ContainerExited` (exit code + log tail) if the container dies
first; `start` removes the container before failing either way,
so a half-started Postgres never leaks.

```blood
.Nothing                                                              // no wait
.MessageOnStdout { message: "ready", timeout_ms: 15000u64 }          // stdout contains
.MessageOnStderr { message: "ready", timeout_ms: 15000u64 }          // stderr contains
.MessageOnEitherStd { message: "ready for connections", timeout_ms: 60000u64 }
.Healthcheck { timeout_ms: 30000u64 }                                // State.Health == healthy
.Http { port: 8080u16, path: "/healthz", expected_status: 200u16, timeout_ms: 30000u64 }
.Tcp { port: 5432u16, timeout_ms: 30000u64 }
.Duration { millis: 500u64 }
.Exit { expected_code: .Some(0i64), timeout_ms: 15000u64 }           // .None = any code
```

Unmapped ports for `Tcp`/`Http` fail `PortNotMapped` before the
first probe instead of timing out. `Http` probes are bounded
(connect timeout = remaining budget, non-blocking reads capped
at 64 KiB, status line parsed without reading the body) and
reject CRLF/whitespace/`#` injection in `path`/`host` before
anything is sent; IPv6 hosts are bracketed in the `Host:` header
with non-default ports included. `Tcp` connects honour the
remaining wait budget instead of blocking indefinitely. A failed
start (copy/start/inspect/wait) removes the container with a
brief 1 s stop grace before failing, so failures never leak.

## Running containers

`start(req)` (and `start_with_host(req, host)` when the daemon is
not on loopback) pulls per policy (`Always` → pull;
`IfNotPresent` → pull only when `image_exists` says absent;
`Never` → never), creates, copies, starts, inspects to capture
mapped ports, then runs the waits. Created containers carry an
ownership label (`neotales.test_containers=true`, unless the
caller set the key) for reaper/orphan sweeps; generated names
fingerprint env *keys* only, never values, so secret env values
cannot be guessed offline from a container name. The returned
`Container`:

```blood
let c = neotales.test_containers.start(req)?
defer c.stop_and_rm()                       // idempotent, ignores failures
c.id()                                      // container id
c.image()                                   // image reference
c.get_host()                                // "127.0.0.1"
c.get_host_port_ipv4(6379u16)?              // host port (fails PortNotMapped)
c.ports()                                   // Map<u16, u16> container->host
c.stdout_to_vec()?                          // demultiplexed stdout bytes
c.stderr_to_vec()?                          // demultiplexed stderr bytes
c.logs_text()?                              // stdout then stderr, lossy text
c.is_running()?
c.exit_code()?                              // Option<i64>; .None while running
c.stop()                                    // stop (10 s grace), errors ignored
c.rm()                                      // force-remove (+anonymous volumes; named volumes are preserved), errors ignored
c.stop_and_rm()                             // both; the defer cleanup
```

### `exec`

```blood
let result = c.exec(
    neotales.test_containers.ExecCommand.new(["echo", "hi"])
        .with_user("root")
        .with_working_dir("/app"))?
assert result.exit_code == 0i64             // non-zero is data, not a failure
assert result.stdout_text() == "hi\n"
assert result.stderr_text() == ""
```

### Availability

`is_available()` never spawns a CLI: it resolves `DOCKER_HOST`
via `resolve_docker_host()` (`tcp://…` → TCP transport,
`unix://…` → that socket, unset/empty → `/var/run/docker.sock`,
anything else → unavailable) and checks `GET /_ping == "OK"`.
Gate live tests with it so Docker-less hosts skip cleanly — and
provide the transport from the same `resolve_docker_host()`
match (see the quick start), never a hardcoded socket, so
rootless and remote daemons work.

## Module recipes (`modules.blood`)

Ready-made `ContainerRequest`s with waits encoded, mirroring
testcontainers-modules:

| Recipe | Image | Port | Readiness |
| --- | --- | --- | --- |
| `postgres(user, password, db)` | `postgres:17-alpine` | 5432 | ready log line + TCP |
| `mysql(MysqlOptions { root_password, user, password, db })` | `mysql:8.4` | 3306 | "ready for connections" (either stream) + TCP |
| `mssql(sa_password)` | `mcr.microsoft.com/mssql/server:2022-latest` | 1433 | ready log line (either) + TCP |
| `redis()` | `redis:7.4.2-alpine` | 6379 | "Ready to accept connections" + TCP |
| `nats()` | `nats:2-alpine` (`-js`) | 4222 | TCP |
| `rabbitmq()` | `rabbitmq:4-alpine` | 5672 | TCP |
| `libsql()` | `ghcr.io/tursodatabase/libsql-server:latest` | 8080 | TCP |
| `clickhouse(user, password, db)` | `clickhouse/clickhouse-server:24.8-alpine` | 8123 | TCP |
| `floci()` | `floci/floci:latest` | 4566 | TCP |
| `dind()` | `docker:27-dind` (privileged, `DOCKER_TLS_CERTDIR=""`) | 2375 | TCP |
| `alpine(cmd)` | `alpine:3.21` running `cmd` | — | — |

```blood
let c = neotales.test_containers.start(neotales.test_containers.redis())?
defer c.stop_and_rm()
let port = c.get_host_port_ipv4(6379u16)?
```

Layer your own waits or ports on top with the same `with_*`
builders before calling `start`.

## Errors

`TestcontainersError` (`describe()` renders one log-safe line:
every field is flattened — CR/LF and control/ANSI bytes can never
inject extra lines or terminal escapes into a test log):

- `Docker { message }` — an Engine API failure (already redacted
  of registry-auth material by `neotales.docker`).
- `WaitTimeout { strategy, timeout_ms, logs_tail }` — the tail is
  the last ~4096 bytes of combined logs, scrubbed of configured
  env values (≥ 4 bytes) and registry-auth material.
- `PortNotMapped { container_port }`
- `ContainerExited { exit_code, logs_tail }` — scrubbed likewise.
- `InvalidConfig { message }` — the validation failures listed
  under "Building requests" (and empty exec argv); raised before
  anything is started.
- `Unavailable { message }` — no daemon answers.

## Develop

```sh
blood test lib/test_containers lib/docker/engine
blood check
blood lint
```

The unit tests (`test_containers_tests.blood`) run anywhere:
they script `DockerTransport.Fixture` responses and assert the
exact wire (paths, headers, tar bodies), with TCP/HTTP waits
exercised against loopback listeners the test binds itself. The
live tests (`test_containers_live_tests.blood`) run against the
`DOCKER_HOST`-resolved daemon (see `resolve_docker_host()`)
when `is_available()` — an alpine message-wait + exec round
trip, an exit-code wait, and a real Redis `PING`/`+PONG` — and
skip cleanly without a daemon.
