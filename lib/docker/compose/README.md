# neotales.docker.compose

Parses and normalizes a bounded Docker Compose model into a deterministic plan.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/compose --name neotales.docker.compose
```

Depends on `neotales.os.env` for environment maps. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Parse YAML or JSON Compose input.** 📦 The bounded YAML reader supports the subset described in the reference, not anchors, aliases, tags, or merge keys.

```blood
let doc = neotales.docker.compose.parse_yaml(r#"
name: demo
services:
  web:
    image: ghcr.io/example/web:${TAG:-dev}
    ports:
      - "${PORT:-8080}:80"
    depends_on: [db]
  db:
    image: postgres:16
"#)?
```

**Resolve variables and order services.** 🧭 Interpolation uses only the map you supply; the process environment is not consulted.

```blood
let resolved = neotales.docker.compose.resolve_with_pairs(doc, [("TAG", "2026.11"), ("PORT", "9090")])?
let plan = resolved.plan()?
let order = plan.startup_order()?
```

**Parse one port spec.** Short and long forms both parse through `parse_port_spec`.

```blood
let port = neotales.docker.compose.parse_port_spec("127.0.0.1::80")?
```

Parsing creates a plan only; this package does not run Docker.

## Licence

[MIT](../../../LICENSE.md)
