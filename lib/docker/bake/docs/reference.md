# neotales.docker.bake reference

Package `neotales.docker.bake` parses the JSON form of a Docker Bake document (`docker-bake.json`), resolves inheritance and variable substitution, and produces a `BakePlan`. It contacts no builder and reads no environment.

## Entry points

| Function | Purpose |
| --- | --- |
| `BakeDocument.from_json(text)` / `parse_json(text)` | Parse a Bake JSON document. |
| `BakeDocument.new()` | An empty document. |
| `BakeDocument.resolve()` | Resolve every target with declared defaults. |
| `BakeDocument.resolve_with_values(caller)` | Resolve with explicit caller variable values. |
| `BakeDocument.plan(requested)` | Plan a group, target, or the default group. Empty request selects `default`. |
| `BakeDocument.plan_with_values(requested, caller)` | Plan with explicit variable values. |
| `parse_and_plan(text, requested)` | Parse and plan in one call. |

## Document accessors

`target_names()`, `group_names()`, `variable_names()`, `group(name)` (`Option<BakeGroup>`), `target(name)` (`Option<BakeTargetDefinition>`), `variable(name)` (`Option<BakeVariable>`).

## Planned targets and plans

`BakeTarget` fields include `name`, `inherits`, `context`, `dockerfile`, `args`, `labels`, `contexts`, `tags`, `platforms`, `target`, `no_cache`, `pull`, `description`, with accessors `arg(name)`, `label(name)`, and `context_ref(name)`. `BakePlan` offers `target(name)`, `target_names()`, `dependencies(name)`, `execution_order()`, `insertion_order_names()`, `len()`, and `is_empty()`. `VariableValues.from_pairs(pairs)`, `new()`, `insert(name, value)`, `get(name)`, `contains(name)`, `names()`, `entries()`, `len()`, `is_empty()`.

## Errors and limits

`BakeError` variants include `InvalidJson`, `DocumentTooLarge { limit }`, `InvalidDocument(message)`, `UnsupportedField { path, field }`, `InvalidName { kind, name }`, `MissingTarget(name)`, `MissingGroup(name)`, `MissingInheritance`, `InheritanceCycle`, `GroupCycle`, `DependencyCycle`, `UnknownSelection(name)`, `InvalidTargetReference`, `DepthLimitExceeded`, `ResourceLimitExceeded`, and `UnresolvedVariable(name)`, with `message()` and `describe()`. Limits: `MAX_DOCUMENT_BYTES` (1 MiB), `MAX_NAME_BYTES` (256), `MAX_INHERITANCE_DEPTH` (64), `MAX_SUBSTITUTION_BYTES` (4 MiB), `MAX_EXPANDED_BYTES` (4 MiB), `MAX_GRAPH_TARGETS` (100000).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Bake JSON documents (`variable`, `group`, `target`) | HCL Bake files (`docker-bake.hcl`) |
| Inheritance with map merge and list/scalar replacement, left to right for multiple bases | Contacting a builder or running a build |
| Groups, target selection, and `target:` named-context dependencies | Reading the process environment or `.env` files for variables |
| Variable defaults plus explicit caller values through `VariableValues` | Fields rejected with `UnsupportedField` in this bounded slice |
| Execution-order planning with cycle detection | Secrets handling beyond what a target definition carries |
