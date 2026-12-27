# neotales.test_containers_lite

Run ephemeral Docker containers from Blood integration tests using the Docker CLI.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/test_containers_lite --name neotales.test_containers_lite
```

No FFI; depends on neotales.exec.

## What you can do

- 🐳 Start containers with service recipes and readiness checks.
- 🧹 Resolve ephemeral ports and clean up containers with defer.

## Examples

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

```blood
let cmd = neotales.test_containers_lite.ContainerRequest.new("alpine:3.21")
    .name_prefix("tcl-demo")
    .env("GREETING", "hi")
    .publish(8080u16)
    .args(["sleep", "30"])
    .run_command()?
assert cmd.program() == "docker"
```

`is_available()` allows tests to skip live work when Docker is unavailable. `start()` removes failed starts; always `defer c.stop()` for successful starts. Published ports bind to loopback and receive an ephemeral host port.

## Licence

Licensed under [MIT](../../LICENSE.md).
