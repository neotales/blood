# neotales.docker.compose

Parse and normalize a bounded Docker Compose model into a deterministic plan.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/compose --name neotales.docker.compose
```

Manifest requires FFI access via neotales.os.env (`allow_ffi: true`).

## What you can do

- 📦 Parse supported YAML and JSON Compose input.
- 🧭 Resolve environment substitutions and startup ordering.

## Examples

```blood
let doc = neotales.docker.compose.parse_yaml("""
name: demo
services:
  web:
    image: ghcr.io/example/web:${TAG:-dev}
    ports:
      - "${PORT:-8080}:80"
    depends_on: [db]
  db:
    image: postgres:16
""")?
let plan = neotales.docker.compose.plan(doc)?
```

```blood
let port = neotales.docker.compose.parse_port_spec("127.0.0.1::80")?
```

The YAML reader intentionally supports a bounded subset, not anchors, aliases, tags, or merge keys. Parsing creates a plan; this package does not run Docker.

## Licence

Licensed under [MIT](../../../LICENSE.md).
