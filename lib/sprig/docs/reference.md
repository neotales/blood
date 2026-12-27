# neotales.sprig reference

Namespace: `neotales.sprig`. Depends on `neotales.gotmpl`, plus Blood `semver` and `regex` packages.

## Registry and dispatch

- `helper_names() -> Vec<str>`: the 191 registered names, sorted. Full list in [recipes](recipes.md).
- `is_helper(name) -> bool`.
- `call(name, args) -> Result<Value, GotmplError>`, `call_with_context(ctx, name, args)`, `call_selected(name, names, args)`, `call_selected_with_context(ctx, name, names, args)`.
- `func_map() -> FuncMap`: every helper name registered.
- `register_all(tmpl)`, alias `with_sprig(tmpl)`, `register_selected(tmpl, names)`, `register_selected_funcs(base, names)`.
- `render(tmpl, data) fails { GotmplError }`, `render_selected(tmpl, data, names)`, `render_with_context(tmpl, data, ctx)`.

The dispatch closure signature expected by `neotales.gotmpl` is `(str, Vec<Value>) -> Result<Value, GotmplError>`, which is exactly `call`.

## SprigContext and SprigLimits

`SprigContext.new()`, `with_env(Vec<(str, str)>)`, `with_env_map(Vec<(str, Value)>)`, `with_now(secs: i64)`, `with_now_nanos(secs: i64, nanos: i64)`, `with_limits(limits)`, `lookup(ctx, name) -> Option<str>`, `limits(ctx)`.

`SprigLimits.new()`, `SprigLimits.default()`, `with_max_string_bytes(n)`, `with_max_collection_items(n)`, `with_max_depth(n)`, `with_max_work(n)`.

## Semantics notes

- Argument order follows Go templates: piped value last.
- `title` upper-cases the first letter of every word and lower-cases the rest; a digit starts a word, so `title "1st place"` is `"1St Place"`. `untitle` is a plain lower-case.
- `join` skips null elements; a null subject is the empty string and a scalar subject is its own text. `sortAlpha` sorts by rendered text.
- `len` here is Go template length: byte length of a string, element count of a list, pair count of a map, and `0` for numbers, booleans, and null instead of an error.
- `deepEqual` is structural by kind and contents: the string `"1"` is not the number `1`.
- String helpers refuse inputs or results past the string byte ceiling (4 MiB by default) before building, and `repeat` with a negative count is refused.
- `urlParse` splits into nine string fields; the path is percent-decoded, the rest is not. `urlJoin` rebuilds a URL, with an opaque value winning over the authority.

## Not supported

- Host access from helpers. Supply environment and time through `SprigContext`.
- Names not in `helper_names()`. Unknown names fail the render with an unknown-function `GotmplError`.
- Unbounded work. Collection, depth, string, and work ceilings refuse oversized inputs.
