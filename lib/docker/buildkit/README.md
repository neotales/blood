# neotales.docker.buildkit

Builds and validates explicit BuildKit solve requests with a deterministic fixture service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/buildkit --name neotales.docker.buildkit
```

## What you can do

**Create a validated solve request.** The package does not connect to a daemon. ✨

```blood
let builder = neotales.docker.buildkit.BuilderSelection.new(
    "fixture",
    neotales.docker.buildkit.BuilderEndpoint.parse("https://builder.example:9443")?)?
let request = neotales.docker.buildkit.SolveRequest.new(
        builder, std.bytes.of_str("FROM scratch\n"), "Dockerfile")?
    .with_platform("linux/amd64")
    .with_tag("example/app:latest")
request.check()?
```

Use `BuildKit.Fixture` to exercise solve calls. This package has no daemon adapter.

## Licence

[MIT](../../../LICENSE.md)
