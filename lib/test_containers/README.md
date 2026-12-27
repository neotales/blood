# neotales.test_containers

Starts and cleans up ephemeral Docker containers through the typed Engine API client.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/test_containers --name neotales.test_containers
```

Depends on `neotales.docker` with `allow_ffi: true` for the Unix-socket transport, and this package also needs `allow_ffi: true`. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Start a container with a recipe.** 🐳 Recipes publish an ephemeral loopback port and wait for readiness, so the returned `Container` is ready to use.

```blood
let container = neotales.test_containers.start(
    neotales.test_containers.postgres("alice", "secret", "appdb"))?
defer container.stop_and_rm()
let port = container.get_host_port_ipv4(5432u16)?
```

**Build your own request.** ✨ `ContainerRequest.new(image)` chains `with_env_var`, `with_exposed_port`, `with_cmd`, `with_wait_for`, `with_mount`, and more.

```blood
let req = neotales.test_containers.ContainerRequest.new("alpine:3.21")
    .with_cmd(["sh", "-c", "echo ready && sleep 30"])
    .with_wait_for(.MessageOnStdout { message: "ready", timeout_ms: 15000u64 })
let container = neotales.test_containers.start(req)?
defer container.stop_and_rm()
let result = container.exec(neotales.test_containers.ExecCommand.new(["echo", "hi"]))?
assert result.exit_code == 0i64
```

**Clean up on every exit path.** `defer container.stop_and_rm()` runs even when a later `?` fails. Gate live tests with `is_available()` to skip cleanly on Docker-less hosts.

## Licence

[MIT](../../LICENSE.md)
