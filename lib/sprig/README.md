# neotales.sprig

Sprig-compatible template helpers for Blood's `neotales.gotmpl` engine: the
deterministic, side-effect-free subset of Masterminds Sprig — strings,
defaults, integer math, lists, dicts, base64 and SHA-2 digests, JSON, and
lexical paths — modelled on the Rust `neotales-sprig` crate and registered
through the `neotales-gotmpl-sprig` bridge shape. Zero dependencies beyond
`neotales.gotmpl` and Blood `std` (`std.enc`, `std.crypto`, `std.json`, `std.text`);
no clock, environment, filesystem, network, or randomness is ever read.

## Install

This package lives at `lib/sprig` in the `neotales/blood` workspace:

```blood
Package {
    name: "neotales.sprig"
    deps: [
        Dep { name: "neotales.gotmpl" }
    ]
}
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/sprig`.
The namespace is `neotales.sprig`. This is a port of `rs/gotmpl/sprig` to pure
Blood; semantics below follow that reference, with Blood deviations
called out explicitly.

## Quick start

Helpers are values in, values out. One dispatch function, [`call`](#the-call-dispatch),
answers every helper by name, and a template renders through it with
`render_custom`:

```blood
let template = neotales.gotmpl.Template.parse("{{ .name | upper | quote }}; {{ .items | join \",\" }}")?
let data = neotales.gotmpl.Value.Map([
    ("name", neotales.gotmpl.Value.Str("acme")),
    ("items", neotales.gotmpl.Value.List([neotales.gotmpl.Value.Str("web"), neotales.gotmpl.Value.Str("api")])),
])
assert template.render_custom(data, neotales.sprig.call)? == "\"ACME\"; web,api"
```

Go template argument order applies throughout: **the piped value is the
last argument**. Helpers therefore take their subject last —
`replace "old" "new" .text`, `"text" | contains "ell"`,
`dict "k" "v" | get "k"`. Two helpers (`get`/`hasKey`) also accept the
map second, exactly as the reference's `MapKey` does.

Or call a helper directly on typed values, without a template:

```blood
let joined = neotales.sprig.call("join", [neotales.gotmpl.Value.Str("-"), neotales.gotmpl.Value.List([neotales.gotmpl.Value.Int(2i64), neotales.gotmpl.Value.Int(3i64)])])?
// joined == neotales.gotmpl.Value.Str("2-3")

let settings = neotales.sprig.call("dict", [neotales.gotmpl.Value.Str("replicas"), neotales.gotmpl.Value.Int(3i64)])?
let replicas = neotales.sprig.call("get", [settings, neotales.gotmpl.Value.Str("replicas")])?
assert replicas.equals(neotales.gotmpl.Value.Int(3i64))
```

(`neotales.gotmpl.Value` has no `Eq` derive, so values compare with
`Value.equals`.)

## The `call` dispatch

```blood
pub fn call(name: str, args: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError>
pub fn call_selected(name: str, names: Vec<str>, args: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError>
pub fn helper_names() -> Vec<str>   // all 95 names, sorted
pub fn is_helper(name: str) -> bool
```

- An unknown name is refused with `GotmplError.unknown_function(name)`.
  That is the signal `render_custom` uses to fall back to the `neotales.gotmpl`
  built-ins, so a Sprig name and a built-in (`len`, `printf`, `index`, …)
  coexist in one template.
- A known helper with wrong arguments is refused with
  `GotmplError.function(name, message)` — arity messages read
  `expects 2 arguments, received 1`, `expects 1 to 3 arguments, received 4`,
  or `expects at least 1 arguments, received 0`.
- `call_selected` answers only the names in `names`; everything else is
  unknown. It backs selective registration below.

## Registering helpers on a template

Blood closures are second-class, so — as with `neotales.gotmpl` itself — a
registration attaches *names* and the dispatch is supplied per render:

```blood
let funcs = neotales.sprig.func_map()
let template = neotales.gotmpl.Template.parse("{{ .name | upper }}")?.with_funcs(funcs.clone())
let opts = neotales.gotmpl.RenderOptions.new()
assert template.render_with_funcs(data, opts, funcs, { (n: str, a: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError> => neotales.sprig.call(n, a) })? == "ACME"
```

| Entry point | Returns | Effect |
| --- | --- | --- |
| `neotales.sprig.func_map()` | `neotales.gotmpl.FuncMap` | fresh registry with all 95 names |
| `neotales.sprig.register_all(tmpl)` | `neotales.gotmpl.Template` | attaches every name to `tmpl` |
| `neotales.sprig.with_sprig(tmpl)` | `neotales.gotmpl.Template` | alias of `register_all` |
| `neotales.sprig.register_selected(tmpl, names)` | `neotales.gotmpl.Template` | attaches only the named helpers (unknown names ignored) |
| `neotales.sprig.register_selected_funcs(base, names)` | `neotales.gotmpl.FuncMap` | `register_selected` for a bare registry |
| `neotales.sprig.render(tmpl, data)` | `str` | renders with every helper (custom-first `call`) |
| `neotales.sprig.render_selected(tmpl, data, names)` | `str` | renders with only `names` available |

```blood
let names: Vec<str> = ["upper", "lower"]
let template = neotales.sprig.register_selected(neotales.gotmpl.Template.parse("{{ .name | upper }}")?, names.clone())
assert neotales.sprig.render_selected(template, data, names)? == "ACME"
// render_selected with the same names on a `lower` template fails with
// UnknownFunction { name: "lower" } — unselected helpers stay unknown.
```

Registered names take precedence over `neotales.gotmpl` built-ins of the same
name (notably `slice`: Sprig's clamping `slice` replaces the built-in
when registered, and `render_custom` consults Sprig first). `len` is
not a Sprig helper here and stays the built-in.

## Function catalog

All 95 helpers. "Subject" is the value a pipeline feeds in last.

### Strings

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `trim` | `trim s` | whitespace off both ends |
| `trimAll` | `trimAll cutset s` | every cutset rune off both ends |
| `trimPrefix` / `trimSuffix` | `trimPrefix p s` | literal prefix/suffix off, only if present |
| `upper` / `lower` | `upper s` | Unicode case mapping of the rendered argument |
| `title` | `title s` | first letter of each word up, the rest down (`"1st place"` → `"1St Place"`) |
| `untitle` | `untitle s` | whole-string lower-case (see Deviations) |
| `repeat` | `repeat n s` | subject × n; negative refused, >4 MiB refused |
| `substr` | `substr start end s` | byte range, clamped (see below) |
| `nospace` | `nospace s` | every whitespace character removed |
| `trunc` | `trunc n s` | first n bytes, or last \|n\| when negative |
| `abbrev` | `abbrev size s` | shortened with `...`; size < 4 or ≥ length leaves `s` whole |
| `quote` | `quote v…` | Go-quoted each non-null, non-empty argument, space-joined |
| `squote` | `squote v…` | single-quoted, internal `'` doubled, space-joined |
| `cat` | `cat v…` | space-join rendered non-null arguments (empty strings kept) |
| `indent` / `nindent` | `indent n s` | pad every line with n spaces; `nindent` adds a leading newline |
| `replace` | `replace old new s` | replace all; empty `old` inserts at every boundary |
| `contains` | `contains needle s` | bool |
| `hasPrefix` / `hasSuffix` | `hasPrefix p s` | bool |
| `splitList` | `splitList sep s` | list of strings; empty `sep` splits per character, empty subject → `[]` |
| `join` | `join sep list` | list rendered and joined; null elements skipped, null subject → `""`, scalar → own text |
| `sortAlpha` | `sortAlpha list` | stable sort by rendered text; scalar → one-element list |
| `camelcase` | `camelcase s` | PascalCase words, underscore runs kept one-short before a word (`"_camel_case"` → `"_CamelCase"`) |
| `snakecase` / `kebabcase` | `snakecase s` | words joined `_` / `-`, lower-cased (`"HTTPServer"` → `"http_server"`) |
| `swapcase` | `swapcase s` | per-character case swap |
| `wrap` | `wrap width s` | greedy word wrap with `\n`; width < 1 leaves text whole, long words never broken |
| `plural` | `plural one many count` | `one` exactly when count is 1 |

Word splitting for the case helpers: anything not a letter or digit ends
a word, and an upper-case letter with a lower-case neighbour starts a
new one — so `HTTPServer` is `HTTP` + `Server` while `HTTPS` stays one
word.

### Defaults and flow

Emptiness is Go template emptiness: null, `false`, numeric zero, and
empty text/list/map are empty; the string `"false"` is not.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `default` | `default fallback value?` | value if non-empty, else fallback; one argument is the fallback; extras ignored. With a missing key: `{{ default "fallback" .missing }}` under `.Default` missing-key policy |
| `empty` | `empty v` | bool |
| `coalesce` | `coalesce v…` | first non-empty; all-empty → the last argument; no arguments → null |
| `ternary` | `ternary a b cond` | `a` when `cond` is truthy, else `b` |
| `all` / `any` | `all v…` | every / some non-empty (vacuous: `all` → true, `any` → false) |
| `fail` | `fail msg` | always refuses the render with `msg` as a `Function` error |

### Math and conversions

Integer helpers coerce booleans to 1/0, floats truncate toward zero, and
strings parse as a decimal integer or truncated decimal (`int "42.9"`
is 42). A non-numeric string is refused rather than read as zero, and
overflow is an error rather than a trap.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `add` | `add n…` | sum (none → 0), checked |
| `add1` | `add1 n` | n + 1, checked |
| `sub` | `sub a b` | a − b, checked |
| `mul` | `mul n…` | product (≥ 1 argument), checked |
| `div` / `mod` | `div a b` | truncated toward zero; remainder takes the dividend's sign; division by zero refused |
| `max` / `min` | `max n…` | largest / smallest (≥ 1 argument) |
| `atoi` / `int` / `int64` | `int v` | one coercion under three names |
| `toString` | `toString v` | rendered text |
| `toStrings` | `toStrings list` | rendered texts; null elements dropped, null → `[]`, scalar → one element |

### Lists

Lists accept a scalar as a one-element list and null as the empty list,
so `append "a" "b"` and `append (list "a") "b"` spell the same `[a b]`.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `list` | `list v…` | the arguments as a list |
| `first` / `last` | `first list` | element, or null on empty |
| `rest` / `initial` | `rest list` | all but the first / last element |
| `append` / `prepend` | `append list v` | new list with v last / first |
| `concat` | `concat list…` | one-level flatten of every argument |
| `reverse` | `reverse list` | reversed copy |
| `uniq` | `uniq list` | first occurrences only |
| `without` | `without list v…` |the first list argument is the list; every other argument is removed |
| `has` | `has needle list` | bool by structural equality; null list → false |
| `compact` | `compact list` | empty elements removed |
| `slice` | `slice list start? end?` | clamped sub-range (out-of-range bounds clamp instead of failing) |
| `chunk` | `chunk size list` | groups of `size`; size < 1 refused |

### Dicts

A dict is `neotales.gotmpl.Value.Map`'s ordered pairs. `dict` keys are rendered
text; a duplicated key keeps its first position and last value.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `dict` | `dict k v…` | alternating keys/values; a trailing key maps to `""` |
| `get` | `get dict key` (either order) | value, or `""` when absent (a stored null stays null) |
| `set` | `set dict key value` | new map with the key set; the original is unchanged |
| `unset` | `unset dict key…` | new map without the named keys |
| `hasKey` | `hasKey dict key` (either order) | bool |
| `keys` | `keys dict…` | every key, sorted; duplicates across maps kept |
| `values` | `values dict` | values in sorted-key order, lining up with `keys` |
| `pick` / `omit` | `pick dict key…` | new map with only / without the named keys; the map may sit anywhere |
| `merge` | `merge dst src…` | deep merge; the destination (first argument) wins every conflict, sources fill in the rest |
| `dig` | `dig k1 k2… default dict` | nested lookup; default on a miss (see Deviations) |

```blood
let merged = neotales.sprig.call("merge", [dst, src])?
// dst {a: 1, nested: {x: 1}} merged with src {a: 9, nested: {y: 2}}
//   == {a: 1 (destination wins), nested: {x: 1, y: 2}}
let found = neotales.sprig.call("dig", [neotales.gotmpl.Value.Str("a"), neotales.gotmpl.Value.Str("b"), neotales.gotmpl.Value.Str("nope"), deep])?
```

### Encoding and hashing

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `b64enc` / `b64dec` | `b64enc s` | padded standard base64 (`std.enc`); decoded bytes read as lossy UTF-8 |
| `sha256sum` / `sha512sum` | `sha256sum s` | lower-case hex digest of the rendered argument |
| `adler32sum` | `adler32sum s` | decimal Adler-32 (`adler32sum "abc"` → `"38600999"`) |
| `toJson` | `toJson v` | compact JSON (`std.json`), map keys sorted |
| `toPrettyJson` | `toPrettyJson v` | two-space indented JSON |
| `fromJson` | `fromJson s` | parsed JSON value; unreadable input → `""` |

`b64dec` never fails a render: unreadable input answers Go's error text
as a value, e.g. `b64dec "!"` renders `illegal base64 data at input byte 0`.
`fromJson` numbers without fraction/exponent become integers when they
fit, others floats, so `toJson`/`fromJson` round-trip (a whole float
keeps its `.0` through `std.json`, so `3.0` stays a float).

### Paths

Two families, as in the reference. `path`-family helpers clean before
splitting; `os*` helpers cut at the last separator without cleaning.
All operations are lexical — no filesystem access, and never a
substitute for a containment check. Paths containing control
characters are refused.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `base` | `base p` | last element of the *cleaned* path (`base "a/b/.."` → `"a"`, `base ""` → `"."`) |
| `dir` | `dir p` | directory of the cleaned path (`dir "a"` → `"."`) |
| `ext` | `ext p` | dot-suffix of the last element, dot included (`ext "a."` → `"."`) |
| `clean` | `clean p` | lexical clean (`"a//b/./c/../d"` → `"a/b/d"`) |
| `isAbs` | `isAbs p` | starts with `/` |
| `osBase` | `osBase p` | last element uncleaned (`osBase "a/b/"` → `""`) |
| `osDir` | `osDir p` | before the last separator, slash runs collapsed (`osDir "a/./b"` → `"a/."`) |
| `osExt` | `osExt p` | extension, except all-dots names and a trailing dot answer `""` |
| `osClean` / `osIsAbs` | `osClean p` | the `filepath` spellings; identical to `clean`/`isAbs` on this platform |

## Deviations and deliberate choices

Documented differences from Masterminds Sprig, inherited from the Rust
reference or imposed by Blood/gotmpl:

- **Deterministic subset only.** No `now`/`date`/`ago` (clock), `neotales.os.env`/
  `expandenv` (environment), regex, semver, URL, UUID, crypto-random, or
  network helpers — the reference's hermetic set minus dates. `is_helper("now")`
  is false.
- **Byte measurement.** `substr`, `trunc`, `abbrev`, and `wrap` measure
  bytes like Go's `strings`, widening cut points outwards to a character
  boundary (`trunc 2 "éclair"` → `"é"`). `wrap` breaking uses byte widths.
- **`untitle` is plain lower-case**, as in the reference, not a
  word-initial un-title. `title`/`swapcase` use single-scalar case
  mapping, so `ß` survives `swapcase` where `upper` makes `SS`.
- **`quote` printable approximation:** Go escapes plus `\xNN` for other
  controls and `\uXXXX` for the common non-printable spaces (U+00A0,
  U+2000–U+200B, line/paragraph separators, BOM); other printable
  Unicode stays literal. `squote` doubles apostrophes (YAML style).
- **`default` ignores arguments past the second**, and `coalesce` with
  every argument empty answers the last one (null when called with none).
- **Integer coercion refuses** non-numeric strings and non-finite or
  out-of-range floats instead of Go's read-as-zero; overflow and
  division by zero are errors, never traps. Results build at most
  4 MiB of text (`repeat`, `indent`).
- **`toString` of null is `<no value>`** (the `neotales.gotmpl` display), not
  Go's `<nil>`. `toStrings` drops null elements.
- **`get` answers `""` for a missing key** (a stored null stays null);
  **`dict` with a trailing key** stores it against `""` rather than
  failing. `keys` is sorted with cross-map duplicates kept; `values`
  follows sorted-key order.
- **`merge`'s destination wins** at every depth (Masterminds agrees);
  there is no `mergeOverwrite` in this subset.
- **`dig` ending on a nested map answers the default.** A path such as
  `dig "a" "nope" $d` where `a` holds a map returns `"nope"` — only a
  scalar final step returns the found value.
- **`without` takes the first list argument as the list**; with no list
  argument it is refused.
- **`b64dec` answers Go's error text** for unreadable input and reads
  decoded bytes as lossy UTF-8; **`fromJson` answers `""`** for
  unreadable input; **`toJson` refuses non-finite floats**.
- **Paths:** `base`/`dir` clean first, so `base "a/b/.."` is `"a"` where
  Go's `path.Base` says `".."`; `ext` answers `"."` for `"a."` while
  `osExt` answers `""`. The `os*` family uses Unix slash semantics
  unconditionally, matching the reference's single-platform choice —
  a Windows host still gets forward-slash answers.
- **No typed per-helper Blood functions.** As in the Rust crate and
  `neotales.gotmpl`'s own design, helpers are reached through `call` on
  `neotales.gotmpl.Value`s; build values with `neotales.gotmpl.Value` constructors (or
  `dict`/`list` inside a template) and compare with `Value.equals`.

## Errors

Everything failing a call is a `neotales.gotmpl.GotmplError`:

- `UnknownFunction { name }` — a name `call` does not implement (or
  `call_selected` was not given). Through `render_custom` this falls
  back to the engine built-ins before surfacing.
- `Function { name, message }` — a known helper refused its arguments:
  wrong arity, a non-numeric string where a number is required,
  division by zero, integer overflow, a dict/list/path of the wrong
  kind, or a `fail` message. `GotmplError.describe` renders
  `template function <name> failed: <message>`.

## Licence

MIT. Port of `neotales-sprig` + `neotales-gotmpl-sprig` (Rust) semantics;
see `src/sprig_tests.blood` for the behavioural specification.
