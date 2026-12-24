# neotales.docker.bake (Blood)

Parse Docker Bake JSON, resolve target inheritance, and plan an ordered
target graph without contacting a builder. A Blood port of
[`neotales-docker-bake`](https://github.com/neotales/rs-docker/tree/dev/bake)
with matching semantics and zero external dependencies (Blood `std` only,
including `std.json`). Two deliberate, documented divergences from earlier
Blood revisions of this package: `BakePlan.target_names()` follows the
Rust crate and returns insertion (selection) order (use
`execution_order()` for topological order), and planning enforces
`MAX_EXPANDED_BYTES` / `MAX_GRAPH_TARGETS` bounds described under
[Limits](#limits); duplicate JSON keys are rejected and expanded
`target:` reference values are redacted from errors.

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
// plan.target("app") returns an Option<BakeTarget> whose dockerfile is
// "Dockerfile" (match on the Option; `?` does not apply inside a
// `fails { BakeError }` function).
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
aggregate (4 MiB), and merged definitions (including inherited
descriptions, which are not expanded) are charged against the same
4 MiB `MAX_EXPANDED_BYTES` budget. Scanning is bytewise, so multi-byte
UTF-8 in any expanded field is handled without trapping.

Variable values are always explicit: nothing reads the process environment
or a `.env` file. `VariableValues.from_pairs(...)` supplies caller values,
which win over declared `default`s; a caller value for an undeclared
variable is rejected so typos cannot disappear silently.

```blood
let document = neotales.docker.bake.parse_json(
    "{\"variable\":{\"TAG\":{\"default\":\"2026.11\"}},\"target\":{\"app\":{\"tags\":[\"app:${TAG}\"]}}}")?
let plan = document.plan_with_values(["app"],
    neotales.docker.bake.VariableValues.from_pairs([("TAG", "2026.11")]))?
// plan.target("app") returns Some(...) with tags == ["app:2026.11"]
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

- `targets` / `execution_order()` — selected targets in **topological
  order**: `target:<name>` context dependencies always come before their
  consumers. This is the order a builder should run.
- `insertion_order` / `target_names()` / `insertion_order_names()` —
  selection order (a target before the dependencies it pulled in), kept
  for comparison with declaration order. `target_names()` matching the
  Rust crate's insertion-order contract is a deliberate semantic fix:
  earlier Blood revisions returned execution order here.
- `target(name)`, `dependencies(name)`, `len()`, `is_empty()`.

Inheritance bases are merged into their consumers and are **not** planned
as separate builds; only named `target:` contexts create plan edges (and
cycles there fail with `DependencyCycle`).

```blood
let graph = document.plan(["default"])?
// graph.insertion_order   == ["app", "base", "lint"]
// graph.target_names()    == ["app", "base", "lint"]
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
- Glob selectors support `*` and `?` (not character classes); patterns
  or candidate names over 256 bytes never match (and over-256-byte
  selectors fail with `UnknownSelection`).
- Duplicate JSON keys are rejected with `InvalidDocument` at every
  level (top-level sections, section entries, target fields, and
  `args`/`labels`/`contexts` maps) instead of merging or last-wins.
- At most `MAX_GRAPH_TARGETS` (100,000) targets may be declared,
  selected, or planned; merged definitions are charged against
  `MAX_EXPANDED_BYTES` (4 MiB) including inherited descriptions.
- `resolve`/`plan` re-validate all variable, group, and target names,
  so directly constructed `BakeDocument` values with invalid or
  duplicate names fail with `InvalidName`/`InvalidDocument`.
- `InvalidTargetReference` carries the offending context key name
  only: expanded reference values are redacted from errors (and from
  the `std.Show` rendering, which is exactly `message()`), so variable
  values cannot leak through diagnostics. `BakeError.describe()` is
  an alias for `message()`.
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
Regression coverage additionally pins multi-byte UTF-8 expansion, a
20-level diamond group DAG, the `MAX_EXPANDED_BYTES` inherited-
description charge, `InvalidTargetReference` secret redaction (error,
`describe()`, and `Show`), duplicate JSON key rejection, direct-
construction name validation, the empty `${}` literal, multi-star
globs, and oversized selector rejection.
