# neotales.gotmpl recipes

## Build data as `Value`

```blood
let data = neotales.gotmpl.Value.map_of([
    ("name", neotales.gotmpl.Value.Str("acme")),
    ("replicas", neotales.gotmpl.Value.Int(3i64)),
    ("enabled", neotales.gotmpl.Value.Bool(true)),
    ("ratio", neotales.gotmpl.Value.Float(1.5)),
    ("tags", neotales.gotmpl.Value.List([neotales.gotmpl.Value.Str("web")])),
    ("note", neotales.gotmpl.Value.Null),
])
assert data.get_field("name") == .Some(neotales.gotmpl.Value.Str("acme"))
assert data.kind_name() == "map"
```

`Value` variants: `.Null`, `.Bool(bool)`, `.Int(i64)`, `.Float(f64)`, `.Str(str)`, `.List(Vec<Value>)`, `.Map(Vec<(str, Value)>)`. Whole floats print with a trailing `.0`; null prints as `<no value>`. Helpers: `as_str`, `as_i64`, `to_f64`, `get_field(key)`, `get_index(index)`, `is_empty` (Go emptiness: false, zero, empty text, empty list or map, null), `is_truthy`, `equals(a, b)`, `to_display_string`. `map_of` keeps the first position and last value of a duplicate key.

## Pick a missing-key policy

```blood
let strict = neotales.gotmpl.Template.parse("{{ .missing }}")?
let relaxed = strict.with_missing_key(.Zero)
let data = neotales.gotmpl.Value.Map([])
assert relaxed.render(data)? == ""
```

- `MissingKey.Error` (the default): a missing field stops rendering with `MissingValue`.
- `MissingKey.Default`: missing evaluates to null and prints as `<no value>`.
- `MissingKey.Zero`: missing evaluates to the empty string.

## Register functions and dispatch

```blood
let funcs = neotales.gotmpl.FuncMap.new().with("upper").with("lower")
let template = neotales.gotmpl.Template.parse("{{ .name | upper }}")?.with_funcs(funcs.clone())
let data = neotales.gotmpl.Value.Map([("name", neotales.gotmpl.Value.Str("blood"))])
let out = template.render_with_funcs(data, neotales.gotmpl.RenderOptions.new(), funcs.clone(), { (name: str, args: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError> => neotales.sprig.call(name, args) })?
assert out == "BLOOD"
```

`FuncMap` methods: `new()`, `with(name)` (by value), `register(name)` (in place), `with_names(names)`, `contains(name)`, `names()`, `len()`, `is_empty()`. Registration is by exact, case-sensitive name. `render_custom(template, data, dispatch)` and `render_custom_with_options` dispatch without a pre-built map form; `render_with_funcs` takes both the map and the dispatch closure.

Builtins provided by this engine (`builtin_names()`, checked with `is_builtin(name)`): `and`, `call`, `eq`, `ge`, `gt`, `html`, `index`, `js`, `le`, `len`, `lt`, `ne`, `not`, `or`, `print`, `printf`, `println`, `slice`, `urlquery`. Registered names take precedence over builtins, including the lazy `and` and `or`.

## Change delimiters and parse options

```blood
let template = neotales.gotmpl.Template.new().delims("[[", "]]")
let parsed = template.parse_with("[[ .name ]]")?
assert parsed.left_delim() == "[["
let bounded = neotales.gotmpl.Template.parse_with_options("hi", neotales.gotmpl.ParseOptions.new().with_max_source_bytes(100u64).with_max_depth(10u64))?
```

`Template.new()` starts empty; `parse(source)` is the static form; `parse_with(source)` parses on an existing template (keeping its delims, funcs, and missing-key policy). Inspect with `left_delim()`, `right_delim()`, `missing_key()`, `funcs()`, `definition_names()`, `has_definition(name)`.

## Bound rendering

```blood
let opts = neotales.gotmpl.RenderOptions.new()
    .with_missing_key(.Zero)
    .with_max_output_bytes(1000000u64)
    .with_max_evaluations(10000u64)
let template = neotales.gotmpl.Template.parse("{{ .name }}")?
let data = neotales.gotmpl.Value.Map([("name", neotales.gotmpl.Value.Str("acme"))])
assert template.render_with_options(data, opts)? == "acme"
```

`RenderOptions` builders: `with_max_depth`, `with_max_steps`, `with_max_evaluations`, `with_max_expansions`, `with_max_iterations`, `with_max_range_iterations`, `with_max_function_calls`, `with_max_output_bytes`, `with_max_live_value_bytes`, `with_missing_key`. `ParseOptions` builders: `with_max_depth`, `with_max_source_bytes`.

## Supported versus not yet supported

| Supported | Not supported |
| --- | --- |
| Go-style actions, pipelines, field and index access, builtins listed above | Helpers beyond the builtins unless you register and dispatch them (see `neotales.sprig`) |
| Custom delimiters, missing-key policies, parse and render limits | Storing Blood closures in a `FuncMap` (names only, by design) |
| Named definitions inspection (`definition_names`, `has_definition`) | Executing template-defined functions beyond what the parser implements; unsupported constructs fail with `UnsupportedAction` |
| Redacted errors that never echo runtime data | Silent missing keys under the default policy |
