# neotales.docker.compose reference

Package `neotales.docker.compose` parses a bounded Compose subset into `ComposeProject`, `ServiceSpec`, `ComposePlan`, and related value types. It never runs Docker and never reads the process environment.

## Entry points

| Function | Purpose |
| --- | --- |
| `parse_yaml(text)` | Parse YAML text into a `ComposeProject`. |
| `parse_json(text)` | Parse JSON text into a `ComposeProject`. |
| `parse(text)` | Parse either spelling through the shared normalizer. |
| `ComposeProject.parse_yaml(text)` / `ComposeProject.parse_json(text)` | Method forms of the free functions. |
| `resolve(project, env)` | Interpolate using a `neotales.os.env.Environment`. |
| `resolve_with_pairs(project, pairs)` | Interpolate using ordered `(str, str)` pairs. |
| `plan(project)` / `project.plan()` | Validate and build a `ComposePlan`. |
| `startup_order(project)` / `project.startup_order()` | Dependency-first service order. |
| `validate_project(project)` | Validation without building a plan. |
| `normalize_project(root)` / `normalize_project_partial(root)` | Normalize a parsed `YamlValue` tree. |
| `yaml_from_json(v)` | Convert a `std.json.Value` into a `YamlValue`. |
| `parse_yaml_value(text)` / `parse_inline(text)` | Low-level YAML tree parsing. |

## Model types

`ComposeProject` (`name`, `version`, `services`, `networks`, `volumes`) with `new()`, `service(name)`, `service_names()`, `with_service(spec)`. `ServiceSpec.new(name, image)` with fields for image, command, entrypoint, environment, env_file, ports, volumes, depends_on, networks, labels, container_name, restart, healthcheck, and more; `environment_value(key)` looks up one entry. Supporting types: `PortMapping`, `VolumeMount`, `VolumeSpec`, `NetworkSpec`, `DependsOn`, `Healthcheck`, `RestartPolicy`, and `ComposePlan` (`new()`, `service(name)`).

`YamlValue` variants: `Null`, `Bool { value }`, `Number { text }`, `Str { value }`, `List { items }`, `Map { pairs }`. Numbers keep their exact written text.

## Merge, env files and profiles

`merge_projects(base, overlay)`, `merge_yaml_documents(base_text, overlay_text)`, `merge_json_documents(base_text, overlay_text)`, `apply_env_files(project, files)`, `resolve_with_env_files(project, env, files)`, `parse_env_file(content)` (returns ordered `(key, Option<value>)` entries; a bare key is a pass-through), `available_profiles(project)`, `select_profiles(project, active)`, `plan_with_profiles(project, active)`, `startup_order_with_profiles(project, active)`.

Limits: `MAX_COMPOSE_SOURCE_BYTES` (4 MiB), `MAX_YAML_NODES` (1000000), `MAX_YAML_DEPTH` (256), `MAX_INTERPOLATED_BYTES` (16 MiB), `MAX_INTERPOLATION_DEPTH` (32), `MAX_ENV_FILE_BYTES` (1 MiB).

Errors: `ComposeError.Parse { message }`, `Invalid { message }`, `MissingVariable { name }`, `Interpolation { message }`, `UnknownService { name }`, with `describe()`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| YAML and JSON Compose documents in the bounded subset | YAML anchors, aliases, tags and merge keys |
| Services with image, command, entrypoint, environment, ports, volumes, depends_on, restart, healthcheck, networks, labels | Running containers or calling the Docker daemon |
| Variable interpolation from a caller-supplied map only (`${VAR}`, `${VAR:-default}`, `${VAR:?message}` forms handled by resolve) | Reading `os.environ` implicitly |
| Project merge (YAML, JSON, or model), env-file application from caller-supplied contents | Reading env files from disk implicitly |
| Profiles: list, select, plan and order with an active set | Secrets, configs and other Compose sections outside the model types above |
| Port, volume and restart short-syntax parsing | Compose extensions beyond the listed `ServiceSpec` fields |
