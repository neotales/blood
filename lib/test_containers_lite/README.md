# neotales.test_containers_lite (Blood)

Spin up real, ephemeral Docker containers (`postgres`, `mysql`,
`mssql`, `libsql`, `clickhouse`, `redis`, `nats`, `rabbitmq`,
`floci`, `docker:dind`, `alpine`, `openssh`, anything else) for
integration tests, by driving the `docker` CLI through
`neotales.exec.Command`. No daemon library, no shell: every
operation is an argv built and run the same way, with deterministic
cleanup and graceful skipping on hosts where Docker is unavailable
(for example macOS/Windows CI runners).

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
(`neotales.exec.which`) and that `docker info` answers within 5 s.
It never fails or panics, so tests wrap their live bodies in it:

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

`stop()` force-removes the container (`docker rm -f -v`, so anonymous
volumes go too) and ignores every failure, so it is safe in
`defer c.stop()` — including a second `stop()` after an explicit one.
`exec` returns a `neotales.exec.Output`; like `Command.output`, a
non-zero exit is data (`code`/`is_ok()`), not a failure. Only a
failure to run `docker` at all fails `ExecFailed`.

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
`mapped_port` (backed by `docker port <id> <port>/tcp`), or
`mapped_endpoint` when the host Docker actually bound matters:

```blood
pub fn pg_port() -> u16 needs { std.sys.Process, std.sys.Env, std.sys.Fs } fails { neotales.test_containers_lite.ContainerError } {
    let c = neotales.test_containers_lite.postgres_request("alice", "secret", "appdb").start()?
    defer c.stop()
    c.mapped_port(5432u16)?
}
```

`publish_fixed(host, container)` is there for the rare test that
genuinely needs a known host port.

### 4. Readiness waits, fail-fast, and failed starts never leak

`wait_log` polls `docker logs`, `wait_tcp` polls a real TCP connect
to the mapped port, and `wait_http` polls a real HTTP `GET` expected
to answer a status — every 100 ms, until ready or out of budget
(each wait gets its own budget, and polls run sequentially in
log → TCP → HTTP order). Three behaviours keep failures honest:

- **Fail fast.** A `wait_tcp`/`wait_http` port that was never
  published fails `InvalidConfig` in validation, before Docker is
  touched. `DockerUnavailable`, a dead container (`No such
  container`), and an unmapped port abort the wait immediately
  instead of spinning out the budget (up to 90 s for MSSQL) and
  reporting a misleading `Timeout`. Transient failures (a
  `docker logs` race right after start, a refused connect) are the
  only things retried.
- **Timeouts carry diagnostics.** A genuine budget expiry fails
  `Timeout` with a scrubbed, truncated tail of the container log
  appended, so a crash-at-startup password-policy failure is
  visible in the message, not hidden behind "timed out".
- **No leaks.** `start()` force-removes the container
  (`docker rm -f -v`) before failing on any readiness error, and if
  `docker run` itself fails or yields an empty/invalid id it removes
  the container by the unique name only that start generated.

Every docker subprocess and socket connect is bounded (see
*timeouts* below), and each readiness poll is clamped to the
remaining wait budget, so one stalled poll cannot overshoot
`timeout_ms` arbitrarily. The `docker` binary is resolved once per
`start()` and threaded through the polls, and the mapped endpoint
is resolved once and cached (the mapping is static once bound).

The built-in recipes encode their own waits (log and TCP budgets
stack sequentially, so `mysql_request` may wait up to 120 s and
`mssql_request` up to 180 s in the worst case):

- `postgres_request(user, password, db)` — `postgres:17-alpine`,
  `POSTGRES_USER`/`POSTGRES_PASSWORD`/`POSTGRES_DB`, ephemeral 5432,
  waits for *"database system is ready to accept connections"* in
  the log (30 s), then for TCP 5432 (30 s).
- `dind_request()` — `docker:27-dind`, privileged,
  `DOCKER_TLS_CERTDIR=""`, ephemeral 2375, TCP wait (30 s).
- `alpine_cmd_request(args)` — `alpine:3.21` running `args`, no waits.
- `mysql_request(MysqlOptions { root_password, user, password, db })`
  — `mysql:8.4`,
  `MYSQL_ROOT_PASSWORD`/`MYSQL_USER`/`MYSQL_PASSWORD`/`MYSQL_DATABASE`,
  ephemeral 3306, waits for *"ready for connections"* in the log
  (60 s), then for TCP 3306 (60 s). Named options, so the three
  passwords cannot be transposed silently.
- `mssql_request(sa_password)` —
  `mcr.microsoft.com/mssql/server:2022-latest` (Express edition; a
  mutable upstream tag, like `libsql_request`'s `:latest`),
  `ACCEPT_EULA=Y`/`MSSQL_SA_PASSWORD`/`MSSQL_PID=Express`,
  ephemeral 1433, waits for *"SQL Server is now ready for client
  connections"* in the log (90 s), then for TCP 1433 (90 s).
- `libsql_request()` — `ghcr.io/tursodatabase/libsql-server:latest`,
  ephemeral 8080, TCP wait (30 s).
- `clickhouse_request(user, password, db)` —
  `clickhouse/clickhouse-server:24.8-alpine`,
  `CLICKHOUSE_USER`/`CLICKHOUSE_PASSWORD`/`CLICKHOUSE_DB` (plus
  `CLICKHOUSE_DEFAULT_ACCESS_MANAGEMENT=1`), ephemeral 8123
  (the HTTP interface), TCP wait (60 s).
- `redis_request()` — `redis:7.4.2-alpine`, ephemeral 6379, log wait
  for *"Ready to accept connections"* (30 s), then TCP (30 s).
- `nats_request()` — `nats:2-alpine -js`, ephemeral 4222, TCP wait
  (30 s).
- `rabbitmq_request()` — `rabbitmq:4-alpine` (default `guest`/`guest`),
  ephemeral 5672, log wait for *"Server startup complete"* (60 s),
  then TCP (60 s).
- `floci_request()` — `floci/floci:latest`, ephemeral 4566, TCP wait
  (30 s). For emulators whose HTTP checker must pass, add
  `.wait_http(4566u16, "/", 200u16, 30000u64)` yourself.

### 5. Secrets never ride the argv in `start()` (but `run_command()` is plaintext)

`start()` renders `--env KEY` with **no value** and carries every
value in the `docker` child's environment (the host environment is
preserved underneath — `PATH`, `DOCKER_HOST`, … — and container
values win on collision). Secrets therefore never appear in the
`docker` process argv (`/proc/<pid>/cmdline`, `ps`, CI logs).

`run_command()`, by contrast, is a pure inspector: it renders
`--env KEY=VALUE` plaintext so tests can pin the exact argv. Never
log its result. For a log-safe rendering use
`run_command_redacted()` (same shape `start()` executes) or
`redacted_display()` (one-line string, env keys only). Failure
messages (`StartFailed`/`ExecFailed` payloads and `describe()`) are
additionally scrubbed of env values (≥ 4 bytes), flattened to one
line, and truncated — safe to log by construction.

### 6. Build the argv without Docker — `run_command()`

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

Malformed requests fail `InvalidConfig` from `run_command` (and
`start`) before anything is built or started: empty image, whitespace,
a leading `-`, or a NUL byte in the image; a name prefix with
whitespace, a leading `-`, or a NUL; env/label keys that are empty or
contain `=`, whitespace, or NUL (a key like `"A=B"` is rejected, never
flattened into `A=B=v`); NUL in any env/label value, entrypoint,
tmpfs spec, command arg, or wait needle; port `0` (published, fixed,
or waited on); the same container port published twice; empty
entrypoint/tmpfs specs; `wait_tcp`/`wait_http` against a port that
was never published; bad HTTP paths (not starting with `/`, or with
whitespace/control bytes) and expected statuses outside 100–599;
empty `wait_log` needles; and zero wait budgets. `InvalidConfig`
messages never echo the offending value back.

### 7. Custom containers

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
`start()` sanitizes the prefix (valid Docker name characters only,
runs of junk collapsed to `-`, leading/trailing non-alphanumerics
stripped, capped at 48 bytes) and appends `-<monotonic stamp>-<16
hex>` mixing the stamp, an atomic sequence, the pid, and a
fingerprint of the image/env *keys*/args — or invents a
`test-containers-lite` base when no prefix was given — so concurrent
runs of the same recipe never collide on the daemon. Capture the id
from `RunningContainer.id()`; never guess it. Only the id is stored
(`start` validates it is 12–64 lowercase hex before use), never the
name, so teardown cannot yank a parallel test's container.

## API overview

- **Errors** (`error.blood`): `ContainerError` — `DockerUnavailable`,
  `StartFailed(str)`, `PortNotMapped(u16)`, `Timeout(str)`,
  `ExecFailed(str)`, `InvalidConfig(str)`; `describe()` renders a
  one-line, truncated summary (safe to log).
  `is_available()` is the Docker probe described above.
- **`ContainerRequest`** (`request.blood`): fluent builder —
  `new(image)`, `name_prefix`, `env`, `publish` (ephemeral loopback),
  `publish_fixed`, `arg`/`args` (container command),
  `entrypoint`, `privileged`, `tmpfs`, `label`, `wait_tcp`,
  `wait_log`, `wait_http`; getters `image()` and
  `container_ports()`; pure argv builders `run_command()`
  (plaintext env — inspector only), `run_command_redacted()` and
  `redacted_display()` (env keys only, log-safe); and `start()`
  (in `running.blood`). `parse_docker_port_output(text)` turns
  `docker port` output (`127.0.0.1:49152`, or the two-line
  IPv4+IPv6 form) into a host port, and `parse_docker_port_endpoint`
  returns `(host, port)` — the host must be an IP literal and the
  port bare digits in 1–65535, or the result is `.None`.
  `is_valid_container_id(id)` reports whether an id is 12–64
  lowercase hex characters.
- **`RunningContainer`** (`running.blood`): `id()`, `host()` (always
  `"127.0.0.1"`, the publish bind), `mapped_port(container_port)`
  and `mapped_endpoint(container_port)` (`(host, port)`, live
  `docker port` resolution), `exec(args)` (`docker exec`, non-zero
  exit is data; empty args fail `ExecFailed`), `logs()`
  (`docker logs` as lossy text, both streams), and the idempotent
  `stop()` (`docker rm -f -v`, errors ignored).
- **Recipes** (`recipes.blood`): `postgres_request`, `dind_request`,
  `alpine_cmd_request`, `mysql_request(MysqlOptions)`,
  `mssql_request`, `libsql_request`, `clickhouse_request`,
  `redis_request`, `nats_request`, `rabbitmq_request`,
  `floci_request` as above.

All live operations take
`needs { std.sys.Process, std.sys.Env, std.sys.Fs }` (plus
`std.sys.Net`/`std.sys.Clock` for the readiness polls in `start`),
which `provide { std.sys.Host }` satisfies in one layer.

**Timeouts.** Every subprocess this package spawns is bounded:
`docker info` 5 s, `docker port` 10 s, `docker rm` 10 s,
`docker logs` 30 s (public; readiness polls use the remaining wait
budget), `docker exec` 120 s, and `docker run` 600 s (first pull of
a large image is the slow path). Readiness subprocess/connect
budgets are clamped to the remaining wait budget.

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
