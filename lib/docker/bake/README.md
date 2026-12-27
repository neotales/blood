# neotales.docker.bake

Parses Docker Bake JSON, resolves target inheritance, and plans selected targets without contacting a builder.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/bake --name neotales.docker.bake
```

Variable values must be supplied explicitly; planning does not read the process environment or `.env` files. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Resolve a selected target.** 🐳 The planner applies inheritance, group selection, and named-target dependencies.

```blood
fn plan_example() -> neotales.docker.bake.BakePlan fails { neotales.docker.bake.BakeError } {
    let document = neotales.docker.bake.BakeDocument.from_json(
        "{\"target\":{\"base\":{\"context\":\".\",\"dockerfile\":\"Dockerfile\"},\"app\":{\"inherits\":[\"base\"]}},\"group\":{\"default\":{\"targets\":[\"app\"]}}}")?
    document.plan(["default"])?
}
```

**Supply variables explicitly.** Caller values override declared defaults through `VariableValues`, and undeclared values fail instead of being ignored.

```blood
let values = neotales.docker.bake.VariableValues.from_pairs([("TAG", "2026.11")])
let resolved = document.resolve_with_values(values)?
```

**Inspect plan order.** `execution_order()` returns dependency-first names, `dependencies(name)` lists direct dependencies, and `target(name)` returns the planned target.

## Licence

[MIT](../../../LICENSE.md)
