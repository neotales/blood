# neotales.docker.compose recipes

Examples use Blood 0.0.30 and the exported API of `neotales.docker.compose`. Tests live in `src/compose_tests.blood`.

## Parse a YAML document

```blood
let doc = neotales.docker.compose.parse_yaml(r#"
name: demo
version: "3.8"
services:
  web:
    image: ghcr.io/example/web:${TAG:-dev}
    command: ["serve", "--port", "8080"]
    environment:
      MODE: test
      EMPTY:
    ports:
      - "${PORT:-8080}:80"
      - "127.0.0.1:9000:9000/udp"
    volumes:
      - ./site:/srv/site:ro
      - data:/data
    depends_on:
      - db
    restart: on-failure:3
  db:
    image: postgres:16
    environment:
      - POSTGRES_PASSWORD
networks:
  appnet:
    driver: bridge
volumes:
  data:
    driver: local
"#)?
assert doc.name == "demo"
assert doc.service_names() == ["web", "db"]
let web = doc.service("web") ?? fail ComposeError.Invalid { message: "web missing" }
assert web.environment_value("MODE") == .Some(.Some("test"))
assert web.environment_value("EMPTY") == .Some(.None)
assert web.ports[1u64].protocol == "udp"
assert web.volumes[0u64].kind == "bind"
assert web.volumes[0u64].read_only == true
```

`environment_value(key)` returns `Option<Option<str>>`: outer `.None` means the key is absent, inner `.None` means a bare pass-through entry. JSON input parses through `parse_json(text)` or `ComposeProject.parse_json(text)` and shares the same normalizer.

## Resolve interpolation with an explicit map

```blood
let doc = neotales.docker.compose.parse_yaml(r#"
name: demo
services:
  web:
    image: ghcr.io/example/web:${TAG}
    environment:
      MODE: ${MODE:-dev}
      PLAIN: ${TAG}-x
    ports:
      - "${PORT:-8080}:80"
"#)?
let resolved = neotales.docker.compose.resolve_with_pairs(doc, [("TAG", "2026.11"), ("PORT", "9090")])?
let web = resolved.service("web") ?? fail ComposeError.Invalid { message: "web missing" }
assert web.image == "ghcr.io/example/web:2026.11"
assert web.environment_value("MODE") == .Some(.Some("dev"))
assert web.ports[0u64].published == .Some(9090u64)
```

The parsed document is unchanged by resolve. A plain missing variable expands to empty text. A `${VAR:?message}` requirement missing from the map fails with `ComposeError.MissingVariable`.

To resolve against a `neotales.os.env.Environment` instead of pairs, call `neotales.docker.compose.resolve(project, env)`.

## Plan and compute startup order

```blood
let plan = neotales.docker.compose.plan(doc)?
let order = neotales.docker.compose.startup_order(doc)?
// The method forms are equivalent:
let plan2 = doc.plan()?
let order2 = doc.startup_order()?
let spec = plan.service("web")
```

`plan` validates the project, resolves `depends_on` edges, and fails with `ComposeError.UnknownService` for a dependency the document does not declare. `startup_order` returns dependency-first ordering.

## Parse individual specs

```blood
let port = neotales.docker.compose.parse_port_spec("127.0.0.1::80")?
let volume = neotales.docker.compose.parse_volume_spec("./site:/srv/site:ro")?
let restart = neotales.docker.compose.parse_restart_spec("on-failure:3")?
```

## Build a project in code

```blood
let spec = neotales.docker.compose.ServiceSpec.new("worker", "ghcr.io/example/worker:1.0")
let project = neotales.docker.compose.ComposeProject.new().with_service(spec)
assert project.service_names() == ["worker"]
```

`ComposeProject.with_service` accepts a `ServiceSpec` whose fields (`command`, `entrypoint`, `environment`, `ports`, `volumes`, `depends_on`, `networks`, `labels`, `container_name`, and more) you set directly.

## Merge documents and env files

```blood
let merged = neotales.docker.compose.merge_yaml_documents(base_text, overlay_text)?
let merged_json = neotales.docker.compose.merge_json_documents(base_text, overlay_text)?
let combined = neotales.docker.compose.merge_projects(base, overlay)?
let with_files = neotales.docker.compose.apply_env_files(project, [(".env", "MODE=test\n")])?
let entries = neotales.docker.compose.parse_env_file("MODE=test\n# comment\nTOKEN\n")?
assert neotales.docker.compose.validate_project(project)? == ()
```

`apply_env_files` and `resolve_with_env_files(project, env, files)` merge caller-supplied dotenv contents; file contents are never read from disk implicitly.

## Select profiles

```blood
let profiles = neotales.docker.compose.available_profiles(project)
let selected = neotales.docker.compose.select_profiles(project, ["debug"])
let order = neotales.docker.compose.startup_order_with_profiles(project, ["debug"])?
let plan = neotales.docker.compose.plan_with_profiles(project, ["debug"])?
```

`ComposeProject.plan_with_profiles(project, active)` is the method form of `plan_with_profiles`.
