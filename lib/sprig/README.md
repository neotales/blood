# neotales.sprig

Sprig-compatible template helpers for Blood's `neotales.gotmpl` engine: full
parity with the Rust `neotales-sprig` crate's 191 registered helpers —
strings, defaults, integer and float math, lists, dicts, base64/base32 and
SHA digests, JSON, lexical paths, regex, URLs, dates and durations, semver,
type reflection, and the `must*` family. Dependencies are `neotales.gotmpl`
plus Blood's first-party `semver` and `regex` packages (both `source: .Blood`,
pure Blood) and Blood `std` (`std.enc`, `std.crypto`, `std.json`, `std.text`).
No clock, environment, filesystem, network, or randomness is ever read
implicitly: the environment and the clock arrive only through an explicit
[`SprigContext`](#environment-and-clock-sprigcontext).

## Install

This package lives at `lib/sprig` in the `neotales/blood` workspace:

```blood
Package {
    name: "neotales.sprig"
    deps: [
        Dep { name: "neotales.gotmpl" }
        Dep { name: "semver", source: .Blood }
        Dep { name: "regex", source: .Blood }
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
pub fn call_with_context(ctx: SprigContext, name: str, args: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError>
pub fn helper_names() -> Vec<str>   // all 191 names, sorted
pub fn is_helper(name: str) -> bool
```

- An unknown name is refused with `GotmplError.unknown_function(name)`.
  That is the signal `render_custom` uses to fall back to the `neotales.gotmpl`
  built-ins, so a Sprig name and a built-in (`printf`, `index`, …)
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
| `neotales.sprig.func_map()` | `neotales.gotmpl.FuncMap` | fresh registry with all 191 names |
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
also a Sprig helper here (see [Types](#types) and [Deviations](#deviations-and-deliberate-choices)):
through `call`/`render_custom` it answers before the built-in, returning
0 for numbers, booleans, and null where the built-in refuses. Plain
`Template.render` still uses the built-in `len`.

## Function catalog

All 191 helpers, matching the Rust reference's registered set exactly.
"Subject" is the value a pipeline feeds in last.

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
| `abbrevboth` | `abbrevboth left size s` | middle kept, ellipsised both ends (`...el...` for `abbrevboth 1 8 "hello world"`); a negative `left` is refused |
| `initials` | `initials s` | first character of each word (`initials "John Doe"` → `"JD"`) |
| `split` / `splitn` | `split sep s` | pieces as a map labelled `_0`, `_1`, … instead of a list; `splitn sep count s` caps the pieces (count 0 → empty map, negative refused) |
| `wrapWith` | `wrapWith width sep s` | `wrap`, joining lines with `sep` instead of a newline |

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
| `addf` / `subf` / `mulf` / `divf` | `addf n…` | float arithmetic (`subf`/`divf` fold from the first argument; a zero divisor is refused). The result is a float when any operand was written as one, else an integer when it lands whole (`mulf 1.5 2` → `3.0`, `addf 1 2` → `3`) |
| `add1f` | `add1f n` | n + 1 as a float computation |
| `maxf` / `minf` | `maxf n…` | largest / smallest argument, returned as written (`maxf 1.4 2 3` → `3`) |
| `float64` | `float64 v` | the argument through the same float computation (`float64 true` → `1`, `float64 "1.5"` → `1.5`) |
| `floor` / `ceil` | `floor v` | whole bound; an integer argument passes through unchanged |
| `round` | `round v places threshold?` | round at `places` decimals (-28..=28) when the scaled fraction reaches the threshold (default 0.5); a whole result is an integer |
| `toDecimal` | `toDecimal v` | the argument's decimal digits re-read in base eight (`toDecimal "0755"` → `493`); non-decimal text is 0, a digit past 7 is refused |
| `biggest` | `biggest n…` | alias of `max` |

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
| `push` / `tuple` | `push list v` | second names for `append` and `list` |
| `seq` | `seq end?` / `seq start end` / `seq start step end` | inclusive numbers as a space-separated **string**; a bad count, zero step, or step away from the end answers `""` |
| `until` / `untilStep` | `until stop` | `[0 … stop)` as a list (descending for a negative stop); `untilStep start stop step` generalises it, a zero step is `[]`; both bounded at a million entries |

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
| `mergeOverwrite` | `mergeOverwrite dst src…` | deep merge; sources win every conflict the destination does not merge into |
| `pluck` | `pluck key dict…` | the value at `key` from every map that holds it, in order |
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
| `b32enc` / `b32dec` | `b32enc s` | padded standard base32 (`std.enc`); `b32dec` answers Go's error text for unreadable input, like `b64dec` |
| `sha1sum` | `sha1sum s` | lower-case hex SHA-1 digest |
| `sha256sum` / `sha512sum` | `sha256sum s` | lower-case hex digest of the rendered argument |
| `adler32sum` | `adler32sum s` | decimal Adler-32 (`adler32sum "abc"` → `"38600999"`) |
| `toJson` | `toJson v` | compact JSON (`std.json`), map keys sorted; `<`, `>`, `&` are left raw (see the XSS note under Deviations) |
| `toPrettyJson` | `toPrettyJson v` | two-space indented JSON |
| `toRawJson` | `toRawJson v` | compact JSON without HTML escaping (see Deviations) |
| `fromJson` | `fromJson s` | parsed JSON value; unreadable input → `""`, as is any input holding a number that overflows `f64` (e.g. `1e500`); `mustFromJson` refuses both as `"invalid JSON"` |

`b64dec` never fails a render for unreadable input: it answers Go's error
text as a value, e.g. `b64dec "!"` renders
`illegal base64 data at input byte 0`. Both decoders strip `\r`/`\n`
line breaks before decoding, as Go's do. Error offsets follow Go: the
first byte outside the alphabet, the first `=` when the padding shape
is wrong (`b64dec "ab=c"` → byte 2), or the start of the incomplete
final quantum (`b64dec "a"` → byte 0). Input past `max_string_bytes`
is refused as a `Function` error instead (see Resource budgets).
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


### Regex

Patterns and subjects run on Blood's first-party `regex` package
(`regex.Matcher`). A pattern it refuses is an error for every helper
except plain `regexMatch`, which answers `false` for it. The `must*`
spellings (see below) additionally refuse when nothing matches —
except `mustRegexMatch` itself, which refuses only an uncompilable
pattern and answers `false` when nothing matches, as the reference
does.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `regexMatch` | `regexMatch pattern s` | bool; an uncompilable pattern answers `false` |
| `regexFind` | `regexFind pattern s` | leftmost match, or `""` |
| `regexFindAll` | `regexFindAll pattern s count` | every match, or the first `count` (`-1` is all, `0` is none) |
| `regexReplaceAll` | `regexReplaceAll pattern replacement s` | Go `$` expansion: `$1`, `${name}`, `$$` for a literal dollar |
| `regexReplaceAllLiteral` | `regexReplaceAllLiteral pattern replacement s` | replacement inserted verbatim |
| `regexSplit` | `regexSplit pattern s count` | pieces; count 0 is `[]`, negative is all, positive keeps the remainder in the last piece |
| `regexQuoteMeta` | `regexQuoteMeta s` | every metacharacter backslash-escaped |

### URLs

Pure lexical splitting, following the reference (which follows .NET
`Uri`): a relative reference's whole text is its path, `scheme:` plus a
non-slash is opaque, `scheme://` introduces an authority, the path is
percent-decoded (query, fragment, and userinfo are not), scheme and host
are lower-cased. Control characters and malformed ports are refused.
These transformations are not validation or authorization.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `urlParse` | `urlParse s` | map with `scheme`, `host`, `hostname`, `port`, `path`, `query`, `opaque`, `fragment`, `userinfo` |
| `urlJoin` | `urlJoin map` | rebuilds the URL; a missing key is `""`, an opaque value wins over the authority, and a separate `port` joins a host that does not already carry one. `scheme` must be a valid scheme (a letter, then letters/digits/`+`/`-`/`.`), `userinfo` must not contain `/`, `?`, `#`, or `@`, and a present `port` must be well-formed whenever given — even when it would not be appended — or the call is refused. A `path` without a leading `/` concatenates directly onto the host |

### Semver

Full versions parse through Blood's `semver.Version` (strict SemVer
2.0.0) after stripping one optional leading `v`/`V`, as Sprig does.
Constraints follow Masterminds' dialect, implemented on top of that
parser (Blood's `semver.VersionReq` is the Cargo dialect and cannot
express it — see Deviations).

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `semver` | `semver s` | map with `Major`, `Minor`, `Patch`, `Prerelease`, `Metadata`, and the as-written `Original` |
| `semverCompare` | `semverCompare constraint version` | bool. `||` disjunctions, comma/space conjunctions, `=`/`==`, `!=`, `>`, `>=`, `<`, `<=`, `~`, `^`, `*`/`x` wildcards, partial versions (`1`, `1.2`), and hyphen ranges (`1.0.0 - 2.0.0`). A prerelease version is refused unless a comparator names the same three numbers with a prerelease |
| `semver.Compare` | `call("semver.Compare", [a, b])` | -1/0/1 by SemVer precedence, build metadata ignored (the receiver form the Rust reference's `Compare` method dispatches to) |

```blood
assert neotales.sprig.call("semverCompare", [neotales.gotmpl.Value.Str("^1.2.3"), neotales.gotmpl.Value.Str("1.9.0")])?.equals(neotales.gotmpl.Value.Bool(true))
```

### Dates and durations

A date value is text: an ISO 8601 timestamp (date, optional time and
fraction, optional offset; no offset means UTC, and the invariant
`M/d/yyyy` date shape is accepted) or bare epoch seconds. Formatting
uses Go's reference-time layout. Two reference quirks are kept: the
`-0700` and `MST` layout elements render the offset with a colon
(`+00:00`), and a two-digit year in a parsed layout reads literally
(`06` is the year 19). Zones are fixed offsets — `UTC` spellings are
zero, a numeric offset such as `+05:30` is itself, and any other name
falls back to UTC for want of a zone database.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `date` | `date layout time` / `date time` | formats with a Go layout; one argument uses the reference layout `2006-01-02 15:04:05 -0700 MST` |
| `dateInZone` / `date_in_zone` | `dateInZone layout time zone` | formats in a fixed-offset zone |
| `htmlDate` / `htmlDateInZone` | `htmlDate time` | the `2006-01-02` date part, in the written (or given) offset |
| `dateModify` / `date_modify` | `dateModify duration time` | adds a Go duration (`"1h30m"`, `"1.5h"`); an unreadable duration leaves the time unchanged in the plain form |
| `toDate` | `toDate layout value` | parses exactly against a layout; an unmatched value answers `0001-01-01T00:00:00.0000000+00:00` in the plain form |
| `duration` | `duration seconds` | seconds rendered Go-style (`125` → `"2m5s"`); unreadable arguments read as 0 |
| `durationRound` | `durationRound duration` | largest whole unit, strictly greater comparisons (`"1h"` → `"60m"`, a nanosecond count `10000000000` → `"10s"`); unreadable text is `"0s"` |
| `unixEpoch` | `unixEpoch time` | whole seconds since the epoch, as a string |
| `now` / `ago` | `now` / `ago time` | the `SprigContext` clock (round-trip spelling) / how long before it the time was, rounded to the second; both refuse without a configured clock |

Round-trip spelling is the reference's: seven fractional digits and a
colon offset, e.g. `2019-06-13T20:39:39.0000000+00:00`.

### Environment and clock (SprigContext)

`env`, `expandenv`, `now`, and `ago` consult a [`SprigContext`](#the-call-dispatch)
carrying an explicit environment and an optional fixed clock — never
process state. A default context has an empty environment and no clock,
so `env` answers `""` and `now`/`ago` refuse rather than reporting this
machine's time.

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `env` | `env name` | the context value for `name`, or `""` (a number is a fine name; a collection is refused) |
| `expandenv` | `expandenv s` | Go `os.Expand` substitution from the context: `${NAME}`, `$NAME`, and one-character names after `$` (`$$`, `$1`); an unterminated `${` and `${}` are dropped, a trailing `$` is literal, unset names are `""` |

When the environment holds a name more than once, the last value wins
(as a map keeps the last value for a duplicated key). `SprigContext`
fields are public and there is no redacted rendering of it: do not log
a context (or its `env` list) verbatim where secrets may be present.

```blood
let ctx = neotales.sprig.SprigContext.new()
    .with_env([("USER", "dev")])
    .with_now(1560458379i64)
let template = neotales.gotmpl.Template.parse("{{ env "USER" }} {{ now }}")?
assert neotales.sprig.render_with_context(template, neotales.gotmpl.Value.Map([]), ctx)? == "dev 2019-06-13T20:39:39.0000000+00:00"
```

`with_now_nanos` normalises its nanosecond argument into
`0..<1_000_000_000`, carrying whole seconds either way. A clock sum
past the `i64` range saturates to that end of the range instead of
trapping; such a clock is far outside the calendar range, so `now`
and `ago` then refuse it (`"a clock timestamp within range"`) rather
than reporting a wrong instant.

### Resource budgets (SprigLimits)

High-amplification helpers are bounded by `SprigLimits`, carried on
`SprigContext`, so an untrusted template cannot make a helper allocate
without bound. `SprigLimits.default()` is 4 MiB of string, 1,000,000
collection items, depth 128, and 10,000,000 units of work — all
nonzero — and a default context (plain `call`/`render`) enforces
exactly those ceilings:

```blood
let limits = neotales.sprig.SprigLimits.default()
    .with_max_string_bytes(1024u64)
    .with_max_collection_items(100u64)
    .with_max_depth(16u64)
    .with_max_work(1000000u64)
let ctx = neotales.sprig.SprigContext.new().with_limits(limits)
```

| Field | Default | Bounds |
| --- | --- | --- |
| `max_string_bytes` | 4194304 | string inputs/results of `repeat`, `nospace`, `replace` (including its `old` argument), `seq`, `indent`/`nindent`, `wrap`/`wrapWith`, `quote`/`squote`/`cat`/`join`, `env`/`expandenv`, `split`/`splitList`/`splitn`, every `regex*` helper (including the `$`-expanded result of `regexReplaceAll` and the doubled output of `regexQuoteMeta`), `b64enc`/`b64dec`/`b32enc`/`b32dec`, `urlParse`/`urlJoin` (including percent-escape expansion), and the string leaves and results of `toJson`/`toPrettyJson`/`toRawJson` (`toPrettyJson` checks its compact form before formatting). `date`/`dateInZone`/`toDate` and `semver`/`semverCompare` inputs are additionally capped at `min(max_string_bytes, 16384)` bytes |
| `max_collection_items` | 1000000 | results of `list`/`tuple`, `append`/`push`, `prepend`, `concat`, `seq`, `until`, `untilStep`, `split`/`splitList`/`splitn`, `regexFindAll`, `regexSplit`, `chunk` (outer list, chunk lists, and elements together), and the combined node count of every argument to `merge`/`mergeOverwrite` |
| `max_depth` | 128 | nesting walked by `deepCopy`, `merge`/`mergeOverwrite`, `toJson`/`toPrettyJson`/`toRawJson` (with total node count also capped by `max_collection_items`) |
| `max_work` | 10000000 | match scanning in `regexFindAll`/`regexSplit` and the match list of `regexReplaceAll` |

A helper that would cross a ceiling refuses before building the result,
with a `Function` error naming the helper (results past a smaller hard
ceiling — 4 MiB for `repeat`/`indent`, 1,000,000 entries for
`seq`/`until` — keep their existing refusals; `repeat` and `indent`
report those as `"result too large"` where the other string helpers
report `"result exceeds maximum string bytes"`). The `must*` forms
re-raise the refusal under the `must*` name, as usual.

### Types

| Helper | Call shape | Behaviour |
| --- | --- | --- |
| `typeOf` / `kindOf` | `typeOf v` | kind string: `string`, `bool`, `int`, `float64`, `slice`, `map`, `invalid` for null |
| `kindIs` / `typeIs` / `typeIsLike` | `typeIs "slice" v` | exact kind equality — `typeIsLike "sl" $list` is false, not a prefix match |
| `len` | `len v` | byte length of a string (`len "☃"` → `3`), element/pair count of a list/map, 0 otherwise |
| `deepEqual` | `deepEqual a b` | structural equality by kind and contents (`"1"` is not `1`) |
| `deepCopy` | `deepCopy v` | a copy sharing no structure with the original |
| `required` | `required msg` | refuses the render with `msg`, like `fail` |

### The `must*` family

Every `must*` name delegates to its plain helper and re-raises a refusal
under the `must*` name with the plain helper's reason:

`mustAppend`, `mustChunk`, `mustCompact`, `mustDeepCopy`, `mustFirst`,
`mustFromJson`, `mustHas`, `mustInitial`, `mustLast`, `mustMerge`,
`mustMergeOverwrite`, `mustPrepend`, `mustPush`, `mustRest`,
`mustReverse`, `mustSlice`, `mustToDate`, `mustToJson`,
`mustToPrettyJson`, `mustToRawJson`, `mustUniq`, `mustWithout`,
`mustRegexFind`, `mustRegexFindAll`, `mustRegexMatch`,
`mustRegexReplaceAll`, `mustRegexReplaceAllLiteral`, `mustRegexSplit`,
`mustDateModify`, `must_date_modify`.

Where the plain helper silently falls back, the `must*` form refuses:
`mustFromJson` on unreadable JSON (`"invalid JSON"`, where `fromJson`
answers `""`), the `mustRegex*` forms when the pattern is uncompilable
or does not match (`"pattern does not match"`) — except
`mustRegexMatch`, which refuses only an uncompilable pattern
(`"cannot compile regex pattern"`) and answers `false` on a non-match,
matching the reference — `mustDateModify` on an unreadable duration
(`"a valid duration"`) or an unreadable date (`"a valid date"`), and
`mustToDate` when the layout does not match
(`"a date matching the layout"`).

## Deviations and deliberate choices

Documented differences from Masterminds Sprig, inherited from the Rust
reference or imposed by Blood/gotmpl:

- **Capabilities are explicit, never ambient.** The full 191-name set of the
  Rust reference is implemented (no UUID, crypto-random, certificate, or
  network helpers exist there either), but the four capability helpers
  (`env`, `expandenv`, `now`, `ago`) read only a caller-supplied
  `SprigContext`. Through plain `call`/`render` the context is empty and
  clock-less: `env "USER"` answers `""` even on a machine with `USER` set,
  and `now` refuses with `helper requires a caller-supplied clock`.
- **`trim` strips Go whitespace**, including U+0085 (NEL) and U+00A0 —
  the set `unicode.IsSpace` uses — where Blood's `str.trim` alone
  would leave U+0085 behind.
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
- **`merge`'s destination wins** at every depth (Masterminds agrees).
  `mergeOverwrite` is implemented alongside it: sources (later
  arguments) win every conflict the destination does not merge into,
  at every depth.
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
- **`len` is a Sprig helper here.** Registered through `call`/`render_custom`
  it answers before the `gotmpl` built-in: byte length for strings, element
  counts for lists and maps, and 0 (not an error) for numbers, booleans,
  and null, as in the Rust reference. Plain `Template.render` still uses
  the built-in.
- **Semver is a plain map.** The Rust reference returns an object value
  whose display is the canonical version and which carries a `Compare`
  method. Blood's `Value` has neither, so `semver` returns a map (with an
  added `Original` field), rendering it prints the map, and the compare
  operation is the registered `semver.Compare` dispatch:
  `call("semver.Compare", [receiver, other])` → -1/0/1. The constraint
  engine is Masterminds', implemented over `semver.Version` parses;
  `semver.VersionReq` is not used because its Cargo dialect differs
  (no `||`, no `!=`, bare `1.2` means `^1.2` there but `1.2.x` here).
  `==` is accepted as an equality operator, per the parity brief.
  Version components are capped at the `i32` range in both `semver`
  and `semverCompare`, so the two helpers accept exactly the same
  spellings (`semver "2147483648.0.0"` is refused).
- **Dates:** zones are fixed offsets with no zone database — an unknown
  zone name renders as UTC exactly as the reference's lookup failure
  does. `-0700` and `MST` layouts print the offset with a colon
  (`+00:00`), and a parsed two-digit year reads literally (`19` is the
  year 19), both inherited from the reference's .NET translation.
  Durations beyond `i64` nanoseconds are refused or truncated rather
  than wrapped.
- **Regex:** patterns run on Blood's `regex` engine, whose refusals
  (backreferences, lookaround beyond the supported negative form,
  over-budget programs) surface as `cannot compile regex pattern` —
  plain `regexMatch` answers `false` for them, as it does for a syntax
  error. Replacement expansion follows Go's `$` rules via the engine's
  template expander.
- **`urlParse` adds a `port` key** to the reference's eight fields;
  `urlJoin` accepts it (joining a host that has no port yet) and ignores
  `hostname`.
- **`toRawJson` currently matches `toJson`** byte for byte: Blood's
  `std.json` writer leaves `<`, `>`, and `&` raw already, so the relaxed
  and compact spellings coincide until `std.json` grows a distinct
  relaxed mode. **Security note:** because neither `toJson` nor
  `toPrettyJson` HTML-escapes `<`, `>`, or `&` (unlike Go Sprig v3's
  `encoding/json` output), their output must not be embedded unescaped
  inside an HTML `<script>` element or other HTML context — the
  sequence `</script>` inside a string would break out. Escape or
  sanitize at the embedding site.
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
