# neotales.docker.buildkit

Builds and validates explicit BuildKit solve requests against a deterministic fixture service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/buildkit --name neotales.docker.buildkit
```

There is no daemon adapter in this package; `BuildKit.Fixture` records requests and replays scripted responses. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Create a validated solve request.** 🚀 The package records the selection and checks it; it does not connect to a daemon.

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

**Exercise solve calls with the fixture.** ✨ Script responses with `FixtureConfig`, provide `BuildKit.Fixture(config)`, then read back `recorded_requests()` and `last_events()`.

```blood
let config = neotales.docker.buildkit.FixtureConfig.for_builder(builder)
    .with_response(neotales.docker.buildkit.SolveResponse.completed("ok-id", ["example/app:latest"]))
provide { neotales.docker.buildkit.BuildKit.Fixture(config) } {
    let response = neotales.docker.buildkit.solve(request)?
    assert response.is_terminal()
}
```

## Licence

[MIT](../../../LICENSE.md)
