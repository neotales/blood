# neotales.docker

Typed Docker Engine API v1.47 client over a mockable HTTP transport, with a per-OS Unix-socket shim.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/engine --name neotales.docker
```

The Unix-socket transport uses FFI. Declare `Dep { name: "neotales.docker", allow_ffi: true }` to use it. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Test against a fixture transport.** 🐳 Each call records its request and consumes one scripted response, so tests need no daemon.

```blood
test "ping against a fixture" {
    let scripted: Vec<DockerResponse> = [DockerResponse.text(200, "OK")]
    provide { DockerTransport.Fixture(scripted) } {
        assert DockerClient.new().ping()? == "OK"
        assert DockerTransport.recorded()[0u64].path == "/_ping"
    }
}
```

**Create and run a container.** The typed client builds the request JSON and paths for you.

```blood
pub fn demo(client: DockerClient) -> str needs { DockerTransport } fails { DockerError } {
    let req = CreateContainerRequest.new("alpine:3.20")
    req.name = "demo"
    req.command = ["echo", "hi"]
    req.env = ["MODE=test"]
    let id = client.create_container(req)?
    client.start_container(id)?
    id
}
```

**Pick a real transport at the root.** Fixture for tests, TCP (`DockerTransport.Tcp`), or the Unix socket (`DockerTransport.Unix`, needs `allow_ffi: true`).

This package covers selected Engine API routes, not the full API. It does not implement Swarm, BuildKit sessions, SSH, or TLS.

## Licence

[MIT](../../../LICENSE.md)
