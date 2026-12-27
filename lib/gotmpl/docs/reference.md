# neotales.gotmpl reference

Namespace: `neotales.gotmpl`. No dependencies.

## Value

Variants: `.Null`, `.Bool(bool)`, `.Int(i64)`, `.Float(f64)`, `.Str(str)`, `.List(Vec<Value>)`, `.Map(Vec<(str, Value)>)`.

Functions: `Value.map_of(pairs)`, `as_str(v) -> Option<str>`, `as_i64(v) -> Option<i64>` (integers as themselves, whole floats in range), `to_f64(v)`, `get_field(v, key)`, `get_index(v, index)`, `is_empty(v)`, `is_truthy(v)`, `kind_name(v)`, `equals(a, b)`, `to_display_string(v)`.

## Template

Constructors: `Template.new()`, `Template.parse(source) fails { GotmplError }`, `Template.parse_with_options(source, opts)`.

Builders: `delims(left, right)`, `with_missing_key(policy)`, `with_parse_options(opts)`, `with_func(name)`, `with_funcs(funcs)`, `parse_with(source) fails { GotmplError }`.

Inspection: `left_delim()`, `right_delim()`, `missing_key()`, `funcs()`, `definition_names()`, `has_definition(name)`.

Rendering: `render(data)`, `render_with_options(data, opts)`, `render_custom(data, dispatch)`, `render_custom_with_options(data, opts, dispatch)`, `render_with_funcs(data, opts, funcs, dispatch)`. All fail with `GotmplError`. Dispatch signature: `(str, Vec<Value>) -> Result<Value, GotmplError>`.

## FuncMap and builtins

`FuncMap.new()`, `with(name)`, `register(name)`, `with_names(names)`, `contains(name)`, `names()`, `len()`, `is_empty()`.

`builtin_names() -> Vec<str>`: `and`, `call`, `eq`, `ge`, `gt`, `html`, `index`, `js`, `le`, `len`, `lt`, `ne`, `not`, `or`, `print`, `printf`, `println`, `slice`, `urlquery`. `is_builtin(name)`.

## Options

- `MissingKey`: `.Default`, `.Zero`, `.Error` (default). `MissingKey.describe(policy)`.
- `ParseOptions.new()`, `with_max_depth(n)`, `with_max_source_bytes(n)`.
- `RenderOptions.new()`, `with_missing_key(policy)`, `with_max_depth(n)`, `with_max_steps(n)`, `with_max_evaluations(n)`, `with_max_expansions(n)`, `with_max_iterations(n)`, `with_max_range_iterations(n)`, `with_max_function_calls(n)`, `with_max_output_bytes(n)`, `with_max_live_value_bytes(n)`.

## Errors

`GotmplError` with `kind()`, `describe(err)`, constructors `new(kind)`, `function(name, message)`, `unknown_function(name)`. `GotmplErrorKind` includes `.UnterminatedAction`, `.UnterminatedComment`, `.EmptyAction`, `.MalformedTrimMarker`, `.InvalidQuotedString`, `.CharacterLiteral`, `.InvalidRange`, `.UnsupportedAction { action }`, `.MissingValue { path }`, and further variants in the source. `UnsupportedAction` payloads contain only static reason codes or kind names and counts, never raw source or runtime data, so they are safe to log.

## Not supported

- Calling a helper that is neither a builtin nor registered and dispatched by the caller. The failure is an unknown-function error naming the function.
- Function values stored in data or in `FuncMap`. Registration is names only.
