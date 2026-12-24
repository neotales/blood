# neotales.gotmpl

A pure Blood implementation of Go's `text/template` language: lexer,
parser, and renderer with dynamic values, resource limits, and an
extensible function registry. Zero dependencies, no I/O.

This is the Blood counterpart of the Rust `neotales-gotmpl` engine
(`rs/gotmpl`): the core Go `text/template` surface (custom delimiters,
`if`/`else if`, `with`, `range` with `break`/`continue`, variable
declaration and reassignment including inline `if $x := …` /
`with $x := …`, `define`/`template`/`block`, pipelines) plus the
escaping/printing built-ins (`print`, `printf`, `println`, `html`, `js`,
`urlquery`, `call`, `slice`). Known gaps and deliberate deviations are
listed under [Deviations](#deviations-from-go-and-from-the-rust-reference);
in particular there is no `else with`, no unsigned-integer or method
values, and `call` dispatches by template-authored name only.

> **Security:** like Go's `text/template` (not `html/template`), this
> engine performs **no automatic escaping** — output is raw unless the
> template explicitly calls `html`, `js`, or `urlquery`. Do not feed
> untrusted text into a template rendered as HTML. Values taken from the
> data are never callable: a string in the data cannot be dispatched as
> a function name (use a literal `{{ call "name" … }}` instead), which
> keeps template data from becoming code.

## Install

```blood
Package { name: "neotales.gotmpl" }
```
is already declared in `lib/gotmpl/package.blood`; add `"lib/gotmpl"` to
your workspace members. The namespace is `neotales.gotmpl`.

## Quick start

Parse once, render against a `Value` many times:

```blood
let template = Template.parse("hello {{ .env.NAME }} on {{ .os }}/{{ .arch }}")?
let data = Value.Map([
    ("env", Value.Map([("NAME", Value.Str("acme"))])),
    ("os", Value.Str("linux")),
    ("arch", Value.Str("x86_64")),
])
assert template.render(data)? == "hello acme on linux/x86_64"
```

Value model (see `src/value.blood`):

| Variant | Go analogue | Printed as |
| --- | --- | --- |
| `Value.Null` | `nil` / invalid | `<no value>` |
| `Value.Bool(b)` | bool | `true` / `false` |
| `Value.Int(n)` | int64 | decimal |
| `Value.Float(f)` | float64 | shortest decimal; whole floats keep `.0` |
| `Value.Str(s)` | string | itself |
| `Value.List(items)` | slice/array | `[a b c]` |
| `Value.Map(pairs)` | map | `map[k:v]` sorted by key |

Helpers: `is_truthy` / `is_empty` (Go emptiness), `to_display_string`,
`get_field`, `get_index` (byte index for strings), `as_str`, `as_i64`,
`to_f64`, `kind_name`, `equals`, and `Value.map_of` (duplicates keep the
first position, last value).

## Language surface

- Text and actions `{{ ... }}`, whitespace trimming `{{- ... -}}`
  (the `-` must be separated from the action by whitespace, as in Go),
  comments `{{/* ... */}}` including trim-marker forms.
- Pipelines `a | b arg`, parenthesised sub-pipelines with field suffixes
  `(expr).Field`, dot `.`, field chains `.User.Name`, root `$`, and
  variables `$x := pipeline` / `$x = pipeline` with Go block scoping.
- Literals: double-quoted strings with Go escapes (`\n`, `\x41`,
  `\u00e9`, octal), raw backtick strings, rune literals (`'a'` → `97`),
  integers (decimal, `0x`, `0o`, `0b`, leading-zero octal, `_`
  separators), floats, `true`/`false`, `nil`.
- Control flow: `if` / `else if` / `else`, `range` (lists and maps —
  maps iterate in sorted key order — with `{{range $i, $v := ...}}`,
  `{{range $v = ...}}`, `break`, `continue`, and an `else` empty branch),
  and `with` / `else` with correct dot restoration. `if` and `with`
  accept an inline declaration (`{{if $x := ...}}`, `{{with $x := ...}}`)
  scoped to the block and its `else` branch; `else with` is not supported.
  A bare `nil` is not a command (`{{ nil }}` is a parse error), though
  `nil` remains a value in argument position.
- Named templates: `define`, `template` (with or without an argument;
  no argument means a null dot), and `block` (define + invoke). Duplicate
  definitions and cyclic template graphs are parse errors.

```blood
let src = "{{ range $i, $v := .items }}{{ $i }}={{ $v }};{{ else }}empty{{ end }}"
let data = Value.Map([("items", Value.List([Value.Str("a"), Value.Str("b")]))])
assert Template.parse(src)?.render(data)? == "0=a;1=b;"
```

## Built-in functions

`and`, `or` (lazy, short-circuiting, return an operand), `not`, `len`,
`index` (chained; strings index to a byte; a single argument returns
the value unchanged), `slice` (lists and strings; string indices are
byte offsets, consistent with `len`/`index`, and must land on character
boundaries; a third index is validated as a capacity bound for lists
and rejected for strings; negative indices count from the end — a
Blood extension retained for compatibility, Go rejects them), `eq`
(first operand compared against each remaining one, stopping at the
first match), `ne`, `lt`, `le`, `gt`, `ge`, `print`, `println`,
`printf` (Go verbs `%v %+v %#v %s %d %o %b %f %e %g %t %q %x %X %c %U %%`
with flags, width, precision, `%[n]` explicit argument indexes, and
`%*`/`%.*` star width/precision; `%f` rounds half to even), `html`,
`js`, `urlquery`, and `call` (dispatch by template-authored name:
`{{ call "len" .items }}` — the name must be a literal, never a value
from the data).

Mixed int/float comparisons are exact (the float is truncated toward
zero inside the `i64` range before comparing), matching the Rust
reference engine rather than Go's float conversion.

## Custom functions (the Sprig shape)

Blood closures are second-class and cannot be stored in a struct, so the
registry holds *names* and the dispatch closure is supplied per render:

```blood
let funcs = FuncMap.new().with("upper").with("lower")
let template = Template.parse("{{ .name | upper }}")?.with_funcs(funcs.clone())
let out = template.render_with_funcs(
    data, RenderOptions.new(), funcs.clone(),
    { (name: str, args: Vec<Value>) -> Result<Value, GotmplError> => neotales.sprig.call(name, args) },
)?
```

Registered names take precedence over built-ins — overriding `and`
makes it eager, like any other callback. Unknown names are
`UnknownFunction` errors, never silently empty.

For a helper library with one `call(name, args)` dispatcher, use
custom-first mode: the dispatcher is consulted for every call, and a
name it answers with `UnknownFunction` falls back to the built-ins.
For built-in `and`/`or` the dispatcher is first probed with no
arguments: only a dispatcher that answers anything other than
`UnknownFunction` overrides them (overrides evaluate eagerly, like
registered names); a dispatcher that answers `UnknownFunction` — the
Sprig shape — keeps the lazy short-circuit. Use
`render_custom_with_options` to combine custom-first dispatch with
explicit `RenderOptions`:

```blood
let out = template.render_custom_with_options(data, RenderOptions.new(), sprig_call)?
```

```blood
let template = Template.parse("{{ .name | shout }}")?
let out = template.render_custom(data, shout_dispatch)?  // a named fn works too
```

A dispatch function refuses a call with
`GotmplError.function(name, message)`; the message is carried through
unchanged and printed by `GotmplError.describe`.

## Missing keys and limits

`MissingKey` mirrors Go's `missingkey` option and applies to field
lookup and to missing `index` map keys:

- `Error` (default): stop with `MissingValue { path }`.
- `Default`: the lookup evaluates to null (`<no value>`).
- `Zero`: the lookup evaluates to the empty string.

```blood
let template = Template.parse("{{ or .region \"local\" }}")?
let strict = Template.parse("{{ or .region \"local\" }}")?
// strict.render(data)? fails with MissingValue
let lenient = strict.with_missing_key(.Default)
assert lenient.render(Value.Map([]))? == "local"
```

`ParseOptions` caps source bytes (1 MiB) and nesting depth (100).
`RenderOptions` caps output bytes (`max_output_bytes`, 4 MiB), evaluation
steps (`max_steps`, 1,000,000 — charged per node, argument, lookup
segment, index, and displayed value), nesting depth (`max_depth`, 100 —
enforced for blocks, pipelines, `call` chains, host-callback results,
and nested values being displayed), range iterations
(`max_range_iterations`, 100,000), function calls, template expansions,
and constructed-value bytes (`max_live_value_bytes`, 16 MiB — a
cumulative budget for strings built by `print`/`printf`/`html`/`js`/
`urlquery`/`slice` and for values returned by host callbacks, never
refunded, which stops exponential unprinted growth such as repeated
`{{ $a = print $a $a }}`). `printf` widths/precisions are bounded by
these caps before any padded text is allocated. All defaults are
nonzero. Exceeding any cap is `ResourceLimitExceeded`. Set the
template's policy with `with_missing_key`, or per render with
`render_with_options`:

```blood
let opts = RenderOptions.new()
    .with_max_output_bytes(65536u64)
    .with_max_steps(10000u64)
    .with_max_depth(32u64)
    .with_max_range_iterations(1000u64)
assert template.render_with_options(data, opts)? == "..."
```

`with_max_evaluations` and `with_max_iterations` remain as the original
spellings of the step and range budgets.

## Custom delimiters

```blood
let template = Template.new().delims("[[", "]]").parse_with("hi [[ .name ]]")?
assert template.render(data)? == "hi acme"
```

Both delimiters must be nonempty and different.

## Errors

Everything failing parse or render is a `GotmplError` wrapping a
`GotmplErrorKind`: `UnterminatedAction`, `UnterminatedComment`,
`EmptyAction`, `MalformedTrimMarker`, `InvalidQuotedString`,
`CharacterLiteral`, `InvalidRange`, `UnsupportedAction`,
`MissingValue`, `MissingVariable`, `MissingTemplate`,
`DuplicateTemplate`, `RecursiveTemplate`, `UnexpectedControl`,
`UnknownFunction`, `Function`, `ResourceLimitExceeded`.
`GotmplErrorKind.describe` renders a one-line diagnostic; template
source text and runtime data are never echoed in diagnostics.
`UnsupportedAction.action` carries only a static reason code, and a
missing `index` map key reports the static `index key not found`
(because the key came from the data and may be a secret), while
`MissingValue.path` carries the template's own field path.

```blood
let kind = try { Template.parse("{{ .name")?; .None } catch { GotmplError { kind } => .Some(kind.clone()) }
assert kind == .Some(.UnterminatedAction)
```

## Deviations from Go and from the Rust reference

Documented, deliberate differences:

- **No unsigned integers.** The value model has only `Int(i64)`;
  integer literals above `i64::MAX` are parse errors.
- **Float printing follows the Rust engine**: whole floats print with
  `.0` (`{{ 3.0 }}` → `3.0`) and scientific notation kicks in outside
  exponent −4..6. Go's `%v`/`%g` verbs inside `printf` use Go's default
  rules instead (`3` for `3.0`, `1e+06` for `1000000.0`, and `%.0f`
  rounding half to even — `2.5` → `2`).
- **`index` on a missing map key follows `MissingKey`**; the Rust
  engine always errors there. Out-of-range list/string indexes always
  error.
- **`range` over an integer or string is `InvalidRange`** (Go 1.22
  integer ranges are not supported).
- **Rune literals** are supported (the Rust engine rejects them).
- **`printf` `%s` on a list** is an error form (`%!s(...)`), not Go's
  byte-slice rendering.
- **Negative `slice` indices count from the end** (retained for
  compatibility); Go rejects negative indices. String `slice` indices
  are byte offsets and must land on character boundaries.
- **`MissingKey.Default`/`Zero` forgive missing parents** (a lookup
  through a missing field yields the policy value); the Rust reference
  rejects missing parents even in its null mode.
- **`printf` `%p` is not supported** (values have no addresses; it
  formats as a bad verb), and there is no `else with` form.
- **Raw `Value.Map` pairs may contain duplicate keys** if built
  directly; equality, display, `len`, and `range` use the effective
  last-wins pairs (the `Value.map_of` rule) rather than the raw list.

## Licence

MIT. Port of `neotales-gotmpl` (Rust) semantics; see
`src/gotmpl_tests.blood` for the behavioural specification.
