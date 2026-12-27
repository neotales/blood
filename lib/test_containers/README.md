# neotales.test_containers

Starts and cleans up ephemeral Docker containers through the Docker Engine API.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/test_containers --name neotales.test_containers
```

## What you can do

**Start a test container.** Provide a Docker transport and stop the container when the test ends. ✨

```blood
let container = neotales.test_containers.start(
    neotales.test_containers.postgres("alice", "secret", "appdb"))?
defer container.stop_and_rm()
let port = container.get_host_port_ipv4(5432u16)?
```

Set `allow_ffi: true` on this dependency. Set `allow_ffi: true` on the `neotales.docker` dependency for its Unix-socket transport. The package talks to a Docker daemon, not the Docker CLI.

## Licence

[MIT](../../LICENSE.md)
