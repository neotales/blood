# neotales.docker.bake recipes

Examples use Blood 0.0.30 and the exported API of `neotales.docker.bake`. Tests live in `src/bake_tests.blood`.

## Parse a document and resolve defaults

```blood
let document = neotales.docker.bake.BakeDocument.from_json(
    r#"{"variable":{"REGISTRY":{"default":"registry.example"},"TAG":{"default":"latest"}},"group":{"default":{"targets":["app"]}},"target":{"app":{"args":{"VERSION":"1.0.0"},"tags":["${REGISTRY}/demo:${TAG}"],"platforms":["linux/amd64","linux/arm64"],"target":"runtime","no-cache":true,"pull":true}}}"#)?
let resolved = document.resolve()?
assert resolved.len() == 1u64
let app = resolved[0u64].clone()
assert app.context == "."
assert app.dockerfile == "Dockerfile"
assert app.tags == ["registry.example/demo:latest"]
assert app.arg("VERSION") == .Some(.Some("1.0.0"))
assert app.arg("MISSING") == .None
```

Defaults: context `DEFAULT_CONTEXT` (`.`), dockerfile `DEFAULT_DOCKERFILE` (`Dockerfile`), default selection name `DEFAULT_NAME` (`default`). The free function `neotales.docker.bake.parse_json(text)` is equivalent to `BakeDocument.from_json(text)`; both fail with `BakeError`.

## Resolve inheritance

Maps (args, labels, contexts) merge key by key. Lists and scalars replace the inherited value. Multiple bases resolve left to right, and the last base wins for a repeated key.

```blood
let document = neotales.docker.bake.parse_json(
    r#"{"variable":{"BASE_TAG":{"default":"base"}},"target":{"base":{"context":"./base","dockerfile":"base.Dockerfile","args":{"MODE":"base","KEEP":"yes"},"tags":["example/base:${BASE_TAG}"],"platforms":["linux/amd64"],"target":"builder","no-cache":true,"pull":false},"app":{"inherits":["base"],"args":{"MODE":"app"},"tags":["example/app:${BASE_TAG}"],"platforms":["linux/arm64"],"target":"runtime","pull":true}}}"#)?
let resolved = document.resolve()?
let app = resolved[1u64].clone()
assert app.context == "./base"
assert app.arg("MODE") == .Some(.Some("app"))
assert app.arg("KEEP") == .Some(.Some("yes"))
assert app.no_cache
assert app.pull
```

## Supply variable values

```blood
let text = r#"{"variable":{"TAG":{"description":"image tag"}},"target":{"app":{"tags":["app:${TAG}"]}}}"#
let document = neotales.docker.bake.parse_json(text)?
let values = neotales.docker.bake.VariableValues.from_pairs([("TAG", "2026.11")])
assert values.get("TAG") == .Some("2026.11")
let resolved = document.resolve_with_values(values)?
assert resolved[0u64].tags == ["app:2026.11"]
```

Without a caller value and without a declared default, resolution fails. A caller value for an undeclared variable also fails. `VariableValues.new()`, `insert(name, value)`, `contains(name)`, `names()`, `entries()`, `len()`, and `is_empty()` manage the map. For a declared default, a caller value overrides it.

## Plan a group or a target

```blood
let document = neotales.docker.bake.parse_json(
    r#"{"group":{"default":{"targets":["app","lint"]},"release":{"targets":["app","test"]}},"target":{"base":{"context":"./base","dockerfile":"Base.Dockerfile"},"app":{"contexts":{"source":"target:base"},"tags":["example/app:latest"]},"lint":{"context":"./lint","dockerfile":"lint.Dockerfile"},"test":{"inherits":["app"],"tags":["example/test:latest"]}}}"#)?
let default_graph = document.plan([])?
assert default_graph.execution_order() == ["base", "app", "lint"]
assert default_graph.dependencies("app") == ["base"]
assert default_graph.dependencies("lint") == []
let release_graph = document.plan(["release"])?
let selected = document.plan(["lint"])?
assert selected.target_names() == ["lint"]
```

An empty request selects the `default` group. Named contexts such as `"source": "target:base"` add plan dependencies. `plan_with_values(requested, caller)` plans with explicit variable values, and the free function `neotales.docker.bake.parse_and_plan(text, requested)` parses and plans in one step.

## Inspect a document

```blood
assert document.target_names() == ["base", "app", "lint", "test"]
assert document.group_names() == ["default", "release"]
let group = document.group("default")
let target = document.target("app")
let variable = document.variable("TAG")
let plan = document.plan(["app"])?
assert plan.len() == 1u64
assert !plan.is_empty()
let planned = plan.target("app")
assert plan.insertion_order_names() == ["app"]
```

`BakeTarget.arg(name)` and `BakeTarget.label(name)` return `Option<Option<str>>` (outer `.None` means the key is absent, inner `.None` means an explicit null). `BakeTarget.context_ref(name)` looks up a named context. `BakeTargetDefinition.empty()` builds an empty definition.
