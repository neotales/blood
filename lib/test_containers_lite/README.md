# neotales.test_containers_lite

Runs ephemeral Docker containers from Blood integration tests using the Docker CLI.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/test_containers_lite --name neotales.test_containers_lite
```

No FFI; depends on `neotales.exec`. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Start a container with a recipe.** 🐳 Recipes publish an ephemeral loopback port and wait for readiness.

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

**Build your own request.** 🧹 Fluent builders produce the exact `docker run` argv, inspectable with `run_command()` before anything starts.

```blood
let req = neotales.test_containers_lite.ContainerRequest.new("alpine:3.21")
    .name_prefix("tcl-demo")
    .env("GREETING", "hi")
    .publish(8080u16)
    .args(["sleep", "30"])
let cmd = req.run_command()?
assert cmd.program() == "docker"
```

`is_available()` lets tests skip live work when Docker is unavailable. Always `defer c.stop()` after a successful `start()`.

## Licence

[MIT](../../LICENSE.md)
