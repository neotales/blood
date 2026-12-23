# neotales.docker.compose

Daemon-free Compose document model, parser, interpolation, and
startup planner — in pure Blood. It is a bounded slice of
[`neotales-docker-compose`](https://github.com/neotales/rs-docker):
the model and pipeline below, with no daemon contact, no file reads,
and no secret materialization.

The one hard rule inherited from the Rust crate: **interpolation
never reads the host process environment.** Values come only from the
explicit `neotales.os.env.Environment` (or ordered pairs) the caller
passes to `resolve`.

## Install

This package lives at `lib/docker/compose` in the `neotales/blood`
workspace (`package.blood` declares `neotales.docker.compose` 0.1.0,
depending on `neotales.os.env`). Consume it from another Blood
project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/docker/compose
```

All symbols live in the `neotales.docker.compose` namespace.

## Model

- `ComposeProject { name, version, services, networks, volumes }` —
  services/networks/volumes keep declaration order.
- `ServiceSpec` — `name`, `image`, `command`/`entrypoint` argv,
  `environment` (ordered pairs; a `.None` value is a pass-through
  entry such as bare `environment: [TOKEN]`), `env_file` (paths as
  written; contents are merged only by `apply_env_files`), `ports`
  (`PortMapping`), `volumes` (`VolumeMount`), `depends_on`
  (`DependsOn`), `networks`, `labels`, `container_name`,
  `working_dir`, `user`, `hostname`, `tty`, `stdin_open`,
  `privileged`, `profiles`, `expose`, `healthcheck` (`Healthcheck`),
  `restart` (`RestartPolicy`).
- `NetworkSpec` / `VolumeSpec` — top-level declarations (`driver`,
  `internal`/`external`, `labels`).
- `ComposePlan { project_name, startup_order, services, networks,
  volumes }` — the concrete plan from `plan(project)`.
- `ServiceSpec.new(name, image)`, `ComposeProject.new()`,
  `.with_service(spec)`, `.service(name)`, `.service_names()` build
  documents programmatically without a parser.

Short-syntax helpers are public: `parse_port_spec` (`"8080:80"`,
`"127.0.0.1:9000:9000/udp"`, `"3000"`),
`parse_volume_spec` (`"./site:/srv:ro"`, `"data:/data"`, `"/anon"`),
and `parse_restart_spec` (`"always"`, `"on-failure:3"`).

## Parsing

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
let same = neotales.docker.compose.parse_json(
    r#"{"name":"demo","services":{"web":{"image":"alpine"}}}"#)?
```

- `parse_yaml(text)`, `parse_json(text)`, and `parse(text)` (dispatches
  on a leading `{`) — also available as `ComposeProject.parse_yaml` /
  `.parse_json`. YAML and JSON normalize to the same project.
- The YAML parser is a documented subset: block mappings/sequences by
  indentation, flow collections (`[a, b]`, `{k: v}`), plain,
  single-quoted, and double-quoted scalars, `#` comments, document
  markers, and literal (`|`) / folded (`>`) block scalars. Anchors,
  tags, merge keys, and multi-line plain scalars are not expanded.
- Normalization: a scalar `command:` becomes a one-element argv;
  `environment` accepts a mapping (null value = pass-through) or a
  list (`KEY=value` or bare `KEY`); `ports`/`volumes` accept short
  strings and long mappings; `depends_on` accepts a name list or a
  mapping with `condition`/`required`; `restart` accepts a scalar or
  a `{condition, max_attempts}` mapping; `healthcheck` keeps `CMD` /
  `CMD-SHELL` argv verbatim. A service without an `image`, a missing
  `services` block, or an out-of-range port fails with `Invalid`.
- Fields outside the bounded model (`build:`, `deploy:`, `x-*`, …)
  are ignored rather than failing the document.

## Interpolation

```blood
pub fn resolved(doc: ComposeProject) -> ComposeProject fails { ComposeError } {
    let env = neotales.os.env.Environment.new(.Unix)
    env.insert("TAG", "2026.11")?
    neotales.docker.compose.resolve(doc, env)?
}
```

`resolve(project, env)` expands every interpolable string (project
and service names, image, argv, environment keys/values, `env_file`
paths, labels, mounts, ports, conditions, healthcheck/restart
fields, top-level network/volume names and drivers) and returns a
new project; the input is unchanged.

- Expansion is `neotales.os.env.expand` against `env` only: a plain
  `${VAR}` missing from the map expands to empty text, `${VAR:-default}`
  uses the default for missing *or empty* values (plain `${VAR-default}`
  only for missing), `${VAR:+alt}`/`${VAR+alt}` select the alternate
  only when set (non-empty with the colon), nested defaults such as
  `${A:-${B}}` resolve, `$$` is a literal dollar, and
  `${VAR:?message}` missing-or-empty fails with `Interpolation`
  (value-free — the message never echoes env values; plain
  `${VAR?message}` only fails when unset).
- Pass-through environment entries (`.None`) are filled from `env`,
  defaulting to an explicit empty string, so "absent" and "set to
  empty" stay distinguishable only where the template says so.
- Short-form ports keep their raw spelling (`PortMapping.raw`) while
  they contain `$`, and are re-parsed after expansion, so
  `"${PORT:-8080}:80"` resolves to a numeric mapping. Long-form
  numeric fields must be literal at parse time.
- `resolve_with_pairs(project, pairs)` builds the environment from an
  ordered `(key, value)` list for callers without an `Environment`.

## Planning

```blood
let order = neotales.docker.compose.startup_order(doc)?
// every depends_on target before its dependents; declaration order
// breaks ties
let plan = neotales.docker.compose.plan(doc)?
// plan.startup_order, plan.services (in startup order),
// plan.networks, plan.volumes
```

- `startup_order` (also `ComposeProject.startup_order`) is a
  deterministic topological sort. An undeclared dependency fails
  with `UnknownService { name }`; a cycle fails with
  `Cycle { services }` naming the still-blocked services in
  declaration order.
- `plan(project)` (also `ComposeProject.plan`) returns the ordered
  services plus networks/volumes: top-level declarations first, then
  any service-referenced network or named volume that was not
  declared, in encounter order.
- Profiles are carried on each service; `select_profiles(project,
  active)` filters to the active set (see below).

## Multi-file merge

`merge_projects(base, overlay)` layers an overlay document over a
base with Compose-style rules: non-empty overlay scalars replace,
`environment`/`labels` upsert by key, `ports` upsert by
`(target, protocol)`, `volumes` by `target`, `depends_on` by service,
list fields (`env_file`, `profiles`, `expose`, service `networks`)
union in declaration order, an overlay `healthcheck`/`restart`
replaces wholesale, and boolean flags can only be turned on by an
overlay (a default `false` is indistinguishable from "unset").
Services union by name in declaration order; top-level
networks/volumes union by name with the same label/driver rules.
The merged project is checked with `validate_project` (every service
has an image, names are unique).

`merge_yaml_documents(base, overlay)` / `merge_json_documents`
parse the base strictly and the overlay as a *partial* document —
overlay services may omit `image` (the base supplies it), which is
how real override files are written.

## env_file contents

Nothing reads files from disk: callers supply contents.
`parse_env_file(content)` parses dotenv text (comments, `export `,
single/double quoting with `\n`/`\t` escapes, bare pass-through
keys, trailing ` #` comments). `apply_env_files(project, files)`
merges `(path, content)` pairs under each service's `environment`
with Compose precedence — files in `env_file` order (later wins),
then the service's own `environment` on top, pass-through entries
included; a declared path with no supplied content fails `Invalid`.
`resolve_with_env_files(project, env, files)` resolves interpolation
first (so `env_file` paths may contain `${...}`) and then applies
the files. The long mapping form of `env_file` (`{path, required}`)
is outside the bounded model; scalar and list path forms parse.

## Profiles

`available_profiles(project)` lists declared profile names, sorted.
`select_profiles(project, active)` keeps unconditional services and
services whose profiles intersect `active` (or every service when
`active` contains `"*"`), then pulls in `depends_on` targets of kept
services even when their own profile is inactive. `plan_with_profiles
(project, active)` plans the selected project.

## Errors

`ComposeError` is an `Eq` enum: `Parse { message }`,
`Invalid { message }`, `MissingVariable { name }`,
`Interpolation { message }`, `UnknownService { name }`, and
`Cycle { services }`. `describe()` is a one-liner that names fields
and services but never interpolated values.

## Security notes

- Nothing here reads files, shells out, or contacts a daemon; bind
  sources and paths are recorded as text.
- `resolve` is the only place values enter the model, and only from
  the caller's explicit environment. Environment values in a resolved
  project are ordinary strings: treat the resolved project as
  secret-bearing and do not log it whole.

## Test

```sh
blood test lib/docker/compose
blood check lib/docker/compose
blood lint lib/docker/compose
```

## Licence

MIT — see the repository `LICENSE.md`.
