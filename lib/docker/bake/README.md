# neotales.docker.bake (Blood)

Parse Docker Bake JSON, resolve target inheritance, and plan an ordered
target graph without contacting a builder. A Blood port of
[`neotales-docker-bake`](https://github.com/neotales/rs-docker/tree/dev/bake)
with matching semantics and zero external dependencies (Blood `std` only,
including `std.json`).

## Install

This package lives at `lib/docker/bake` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/docker/bake
```

Examples below are from a consuming package, so names carry the
`neotales.docker.bake.` prefix.

## Parse and plan

`BakeDocument.from_json` (alias `parse_json`) parses Docker Bake's
normalized JSON shape — `variable`, `group`/`groups`, and `target` — into
`BakeDocument { variables, groups, targets }` of `BakeVariable`, `BakeGroup`,
and `BakeTargetDefinition`, retaining declaration order. The parser is
strict: unknown fields at any level fail with `UnsupportedField`, wrong
shapes fail with `InvalidDocument`, names must be `[A-Za-z0-9_-]` within 256
bytes, and documents over 1 MiB fail with `DocumentTooLarge`. Both `group`
and `groups` spellings are accepted (using both at once is an error).

```blood
pub fn plan_example() -> neotales.docker.bake.BakePlan fails { neotales.docker.bake.BakeError } {
    let document = neotales.docker.bake.BakeDocument.from_json(
        "{\"target\":{\"base\":{\"context\":\".\",\"dockerfile\":\"Dockerfile\"},\"app\":{\"inherits\":[\"base\"],\"tags\":[\"example/app:latest\"]}},\"group\":{\"default\":{\"targets\":[\"app\"]}}}")?
    document.plan(["default"])?
}
// plan.target("app")?.dockerfile == "Dockerfile"
```

`parse_and_plan(text, requested)` is the one-call form.

## Inheritance, variables, and defaults

Resolution merges each target's bases left-to-right, then the target itself:
map fields (`args`, `labels`, `contexts`) merge by key, list fields
(`tags`, `platforms`) replace, and present scalars replace. A `null` arg or
label value is kept as an explicit null (the Dockerfile-default marker).
Inheritance cycles fail with `InheritanceCycle` carrying the trace;
missing bases fail with `MissingInheritance`. Nesting beyond 64 levels
fails with `DepthLimitExceeded`.

Materialization applies the defaults `context = "."` and
`dockerfile = "Dockerfile"`, expands `${NAME}` references in context,
dockerfile, args, labels, contexts, tags, platforms, and target stage
(descriptions are not expanded), drops empty/duplicated list entries, and
rejects unresolved names with `UnresolvedVariable`. An unterminated `${`
and an empty `${}` stay literal. Substitution output is bounded in
aggregate (4 MiB).

Variable values are always explicit: nothing reads the process environment
or a `.env` file. `VariableValues.from_pairs(...)` supplies caller values,
which win over declared `default`s; a caller value for an undeclared
variable is rejected so typos cannot disappear silently.

```blood
let document = neotales.docker.bake.parse_json(
    "{\"variable\":{\"TAG\":{\"default\":\"2026.11\"}},\"target\":{\"app\":{\"tags\":[\"app:${TAG}\"]}}}")?
let plan = document.plan_with_values(["app"],
    neotales.docker.bake.VariableValues.from_pairs([("TAG", "2026.11")]))?
// plan.target("app")?.tags == ["app:2026.11"]
```

`document.resolve()` / `resolve_with_values(values)` return every declared
target as a resolved `BakeTarget` in declaration order, after validating all
groups (cycles, missing members) and named-context graphs, even for targets
a later selection will not use.

## Selection and the topological plan

`document.plan(requested)` expands selectors into a `BakePlan`:

- An empty selection chooses the `default` group or target when present,
  otherwise all declared targets.
- Group names take precedence over target names; groups nest and
  deduplicate. `*`/`?` glob selectors match groups first, then targets.
- Unknown selectors fail with `UnknownSelection`.

`BakePlan` carries `requested`, `edges` (named-context dependencies), and
`inheritance` (direct bases), plus:

- `targets` / `execution_order()` / `target_names()` — selected targets in
  **topological order**: `target:<name>` context dependencies always come
  before their consumers. This is the order a builder should run.
- `insertion_order` — selection order (a target before the dependencies it
  pulled in), kept for comparison with declaration order.
- `target(name)`, `dependencies(name)`, `len()`, `is_empty()`.

Inheritance bases are merged into their consumers and are **not** planned
as separate builds; only named `target:` contexts create plan edges (and
cycles there fail with `DependencyCycle`).

```blood
let graph = document.plan(["default"])?
// graph.insertion_order   == ["app", "base", "lint"]
// graph.execution_order() == ["base", "app", "lint"]
// graph.dependencies("app") == ["base"]
```

Planning is deterministic: the same document and selectors always produce
an equal plan.

## Limits

- JSON shape only — no HCL, no Compose conversion, no Go-template rendering,
  no dotenv loading. Bounded target fields are `inherits`, `context`,
  `dockerfile`, `args`, `labels`, `contexts`, `tags`, `platforms`, `target`,
  `no-cache`, `pull`, and `description`; anything else is rejected.
- Glob selectors support `*` and `?` (not character classes).
- Variable lookup is exact-name; there is no interpolation in variable
  defaults themselves (a default containing `${...}` is substituted where
  it is used, once).
- This package never contacts a builder, injects a solver, or reads the
  process environment. Pair the resulting `BakePlan` with
  `neotales.docker.buildkit` to solve.

## Tests

```sh
blood test lib/docker/bake
blood check lib/docker/bake
blood lint lib/docker/bake
```

The suite mirrors the Rust crate's planning fixtures: defaults and variable
expansion, inheritance merge rules and multi-base precedence, caller-value
override and rejection, group/named-context expansion with execution order,
group deduplication, glob selection, inheritance/group/dependency cycle
traces, unknown fields and shapes, both group spellings, declaration vs
execution order, literal `${` handling, and the document size bound.
Edge coverage adds `VariableValues.insert` replace-in-place ordering,
expansion across contexts/labels/args/platforms/stage (but not
description), diamond named-context graphs, invalid vs missing
`target:` references, the 64-level inheritance depth limit (declared
leaf-first so resolution actually recurses), the 256-byte name bound,
and error messages that name fields without echoing variable values.
