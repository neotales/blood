# neotales.sprig recipes

## Render in a template

```blood
let template = neotales.gotmpl.Template.parse("{{ .name | upper | quote }}")?
let data = neotales.gotmpl.Value.Map([("name", neotales.gotmpl.Value.Str("acme"))])
assert template.render_custom(data, neotales.sprig.call)? == "\"ACME\""
```

Argument order follows Go templates: the piped value is the last argument, so a pipeline `"text" | contains "ell"` and a call `contains "ell" "text"` agree. Helpers that take a subject put it last, as in `replace "old" "new" .text`.

## Register every helper, or a selected set

```blood
let tmpl = neotales.sprig.register_all(neotales.gotmpl.Template.parse("{{ .name | upper }}")?)
let data = neotales.gotmpl.Value.Map([("name", neotales.gotmpl.Value.Str("acme"))])
assert neotales.sprig.render(tmpl, data)? == "ACME"
```

`register_all` and its alias `with_sprig` attach `func_map()` (every name from `helper_names()`) to a template. `register_selected(tmpl, names)` and `register_selected_funcs(base, names)` register only listed helpers that `is_helper` accepts; other names stay unknown. Render selected sets with `render_selected(tmpl, data, names)`, or render any template with `render(tmpl, data)` after registering.

## Supply environment and time explicitly

Helpers never read the host clock or environment. `env`, `expandenv`, `now`, `ago`, and date helpers take their inputs from a `SprigContext`:

```blood
let ctx = neotales.sprig.SprigContext.new()
    .with_env([("APP_MODE", "prod")])
    .with_now(1700000000i64)
let mode = neotales.sprig.call_with_context(ctx, "env", [neotales.gotmpl.Value.Str("APP_MODE")])?
assert mode.equals(neotales.gotmpl.Value.Str("prod"))
```

`SprigContext` builders: `with_env(pairs)`, `with_env_map(pairs of Value)`, `with_now(secs)`, `with_now_nanos(secs, nanos)`, `with_limits(limits)`, plus `lookup(ctx, name)` and `limits(ctx)`. Bound work with `SprigLimits`: `SprigLimits.new()` or `default()`, then `with_max_string_bytes`, `with_max_collection_items`, `with_max_depth`, `with_max_work`. Call the context variants `call_with_context` and `call_selected_with_context`, and render with `render_with_context(tmpl, data, ctx)`.

## Call helpers directly in Blood tests

```blood
let settings = neotales.sprig.call("dict", [neotales.gotmpl.Value.Str("replicas"), neotales.gotmpl.Value.Int(3i64)])?
let replicas = neotales.sprig.call("get", [settings, neotales.gotmpl.Value.Str("replicas")])?
assert replicas.equals(neotales.gotmpl.Value.Int(3i64))
assert neotales.sprig.helper_names().len() == 191u64
```

`call(name, args)` returns `Result<Value, GotmplError>`; an unknown name fails rather than guessing. `call_selected(name, names, args)` dispatches only within the selected set.

## Helper families (from `helper_names()`)

Strings: `upper`, `lower`, `title`, `untitle`, `trim`, `trimAll`, `trimall`, `trimPrefix`, `trimSuffix`, `contains`, `hasPrefix`, `hasSuffix`, `replace`, `repeat`, `substr`, `trunc`, `abbrev`, `abbrevboth`, `initials`, `nospace`, `wrap`, `wrapWith`, `quote`, `squote`, `cat`, `indent`, `nindent`, `camelcase`, `kebabcase`, `snakecase`, `swapcase`, `plural`, `split`, `splitList`, `splitn`, `join`, `sortAlpha`.

Defaults, math, types: `default`, `empty`, `coalesce`, `ternary`, `all`, `any`, `add`, `add1`, `sub`, `mul`, `div`, `mod`, `max`, `min`, `biggest`, `ceil`, `floor`, `round`, `addf`, `subf`, `mulf`, `divf`, `maxf`, `minf`, `add1f`, `until`, `untilStep`, `seq`, `int`, `int64`, `float64`, `atoi`, `toDecimal`, `toString`, `toStrings`, `kindIs`, `kindOf`, `typeIs`, `typeIsLike`, `typeOf`, `deepEqual`, `deepCopy`, `len`.

Lists and dicts: `list`, `tuple`, `first`, `last`, `rest`, `initial`, `append`, `push`, `prepend`, `concat`, `reverse`, `uniq`, `without`, `has`, `compact`, `slice`, `chunk`, `dict`, `get`, `set`, `unset`, `hasKey`, `keys`, `values`, `pick`, `omit`, `merge`, `mergeOverwrite`, `dig`, `pluck`.

Encoding and crypto digests: `b64enc`, `b64dec`, `b32enc`, `b32dec`, `toJson`, `toPrettyJson`, `toRawJson`, `fromJson`, `sha1sum`, `sha256sum`, `sha512sum`, `adler32sum`.

Paths, regex, URLs: `base`, `dir`, `clean`, `ext`, `isAbs`, `osBase`, `osDir`, `osClean`, `osExt`, `osIsAbs`, `regexMatch`, `regexFind`, `regexFindAll`, `regexReplaceAll`, `regexReplaceAllLiteral`, `regexSplit`, `regexQuoteMeta`, `urlParse`, `urlJoin`.

Dates and semver: `now`, `ago`, `date`, `dateInZone`, `dateModify`, `date_in_zone`, `date_modify`, `htmlDate`, `htmlDateInZone`, `toDate`, `duration`, `durationRound`, `unixEpoch`, `semver`, `semverCompare`, `semver.Compare`.

Environment and flow: `env`, `expandenv`, `fail`, `required`.

`must*` family: `mustAppend`, `mustChunk`, `mustCompact`, `mustDateModify`, `must_date_modify`, `mustDeepCopy`, `mustFirst`, `mustFromJson`, `mustHas`, `mustInitial`, `mustLast`, `mustMerge`, `mustMergeOverwrite`, `mustPrepend`, `mustPush`, `mustRegexFind`, `mustRegexFindAll`, `mustRegexMatch`, `mustRegexReplaceAll`, `mustRegexReplaceAllLiteral`, `mustRegexSplit`, `mustRest`, `mustReverse`, `mustSlice`, `mustToDate`, `mustToJson`, `mustToPrettyJson`, `mustToRawJson`, `mustUniq`, `mustWithout`. The non-`must` forms of fallible helpers return a benign empty or zero result on bad input where the reference does; the `must*` forms fail the render. `fail` always refuses the render with the rendered message; `required "msg" $val` returns `$val` when non-empty and refuses with `msg` when it is empty.

## Supported versus not yet supported

| Supported | Not supported |
| --- | --- |
| All 191 names in `helper_names()`, dispatched by `call` | Any helper outside that list: `is_helper` is false and `call` fails |
| Deterministic helpers; env and time only via `SprigContext` | Reading host clock, environment, filesystem, or network inside a helper |
| Selected registration so unlisted helpers stay unknown | Implicit registration of every helper on every template |
| String, collection, and depth limits via `SprigLimits` | Unbounded `repeat` or `indent` output (refused past the ceilings) |
