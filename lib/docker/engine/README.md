# neotales.docker

Models selected Docker Engine API v1.47 routes and sends them through a mockable HTTP transport.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/engine --name neotales.docker
```

The Unix-socket transport uses FFI. Declare `Dep { name: "neotales.docker", allow_ffi: true }` to use it.

## What you can do

**Use a fixture transport in tests.** Each call records its request and consumes one response. 🐳

```blood
test "ping against a fixture" {
    let scripted: Vec<DockerResponse> = [DockerResponse.text(200, "OK")]
    provide { DockerTransport.Fixture(scripted) } {
        assert DockerClient.new().ping()? == "OK"
        assert DockerTransport.recorded()[0].path == "/_ping"
    }
}
```

**Build and send API requests.** The fixture transport is deterministic; TCP and Unix transports are also available.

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

This package covers selected routes, not the full Engine API. It does not implement Swarm, BuildKit sessions, SSH, or TLS.

## Licence

[MIT](../../../LICENSE.md)
