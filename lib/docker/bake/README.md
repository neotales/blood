# neotales.docker.bake

Parses Docker Bake JSON, resolves target inheritance, and plans selected targets without contacting a builder.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/bake --name neotales.docker.bake
```

## What you can do

**Resolve a selected target.** The planner applies inheritance and Docker Bake defaults. 🐳

```blood
fn plan_example() -> neotales.docker.bake.BakePlan fails { neotales.docker.bake.BakeError } {
    let document = neotales.docker.bake.BakeDocument.from_json(
        "{\"target\":{\"base\":{\"context\":\".\",\"dockerfile\":\"Dockerfile\"},\"app\":{\"inherits\":[\"base\"]}},\"group\":{\"default\":{\"targets\":[\"app\"]}}}")?
    document.plan(["default"])?
}
```

Variable values must be supplied explicitly. Planning does not read the process environment or `.env` files.

## Licence

[MIT](../../../LICENSE.md)
