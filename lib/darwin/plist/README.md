# neotales.darwin.plist

Pure-Blood Apple Property List parser and serializer: both XML 1.0
plists and binary `bplist00` plists, with strict size, depth,
object-count, cycle, and decoded-byte bounds. No dependencies and no
I/O — parsing and serialization are identical on Linux, macOS,
Windows, and any other target.

| Format | Detection | Notes |
| --- | --- | --- |
| XML 1.0 (`<?xml ...?><plist version="1.0">`) | default | `dict`, `array`, `string`, `integer` (decimal or `0x` hex), `real`, `true`/`false`, `data` (base64), `date` (ISO-8601); entities and numeric character references resolved |
| Binary (`bplist00`) | `bplist00` header | null-free marker set: bool, int (1/2/4/8/16-byte), real (f32/f64), date, data, ASCII and UTF-16BE strings, UID, array, dict; extended lengths supported |

## Install

This package lives at `lib/darwin/plist` in the `neotales/blood`
workspace (`package.blood` declares `neotales.darwin.plist` 0.1.0,
`deps: []`). Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/darwin/plist
```

All symbols live in the `neotales.darwin.plist` namespace. Examples
below are written as a consumer in another namespace would write them.

## Examples

### 1. Parse either format with `parse`

`parse(bytes)` sniffs the `bplist00` header and otherwise decodes the
input as UTF-8 XML. `parse_xml` and `parse_binary` force one format.

```blood
pub fn read_label(xml: str) -> str fails { neotales.darwin.plist.PlistError } {
    let value = neotales.darwin.plist.parse_xml(xml)?
    value.get_string("Label") ?? ""
}
```

### 2. Typed accessors

`PlistValue` is an enum: `Dict` (insertion-ordered `Map<str, PlistValue>`),
`Array`, `String`, `Integer`, `Real`, `Bool`, `Data`, `Date`
(Apple-epoch seconds), and `Uid`. Accessors return `None` on a type
mismatch instead of trapping.

```blood
pub fn count_of(value: neotales.darwin.plist.PlistValue) -> i64 {
    value.get_i64("Count") ?? 0i64
}
```

`as_dict`, `as_array`, `as_str`, `as_i64`, `as_real`, `as_bool`,
`as_data`, `as_date`, `as_uid`, `is_dict`, `is_array`, `get_key`,
`get_string`, `get_i64`, `get_bool`, and the structural `equals`
(dict order-insensitive) are all available. Constructors:
`PlistValue.new_dict(pairs)` and `PlistValue.new_array(items)`.

### 3. Serialize XML or binary

```blood
pub fn render() -> str fails { neotales.darwin.plist.PlistError } {
    let value = neotales.darwin.plist.PlistValue.new_dict([
        ("Label", .String("com.example.worker")),
        ("RunAtLoad", .Bool(true)),
    ])
    neotales.darwin.plist.to_xml(value)?
}
```

`to_binary(value)` emits a `bplist00` buffer. UIDs use the binary UID
marker and, in XML, Apple's `CF$UID` dictionary convention
(`<dict><key>CF$UID</key><integer>n</integer></dict>`), so a UID
round-trips through both formats.

## Bounds and strictness

- Input and output are capped at `MAX_PLIST_BYTES` (16 MiB); nesting
  at `MAX_PLIST_DEPTH` (64); decoded/serialized objects at
  `MAX_PLIST_OBJECTS` (65,536) — all reported as `LimitExceeded`.
- A cyclic binary object graph fails with `CyclicReference`; a binary
  payload that runs into the next object, the offset table, or the
  trailer is rejected instead of being decoded as data.
- XML is strict: attributes must be quoted, unique, and
  whitespace-separated (at most eight per tag); the `<?xml ...?>`
  declaration, when present, must be lowercase, first, and carry
  `version="1.0"` first; XML-1.0-forbidden characters are rejected
  everywhere in the document and cannot be serialized.
- Non-finite reals (`NaN`, infinities) are rejected by both parsers
  and both serializers. Dates accept years `0001`–`9999` with
  millisecond precision (fractional seconds round half-up).
- The `null`/`fill` binary markers have no `PlistValue` variant and
  are rejected as unsupported.

## Errors

Every failure is a `PlistError` (`LimitExceeded(str)`,
`CyclicReference`, `InvalidFormat(str)`). Messages are fixed generic
reasons — they never echo input text — so an error value is safe to
log. `PlistError.describe()` renders a short message.

## Testing

```sh
blood test lib/darwin/plist
blood check
blood lint lib/darwin/plist
```

The suite in `src/plist_tests.blood` covers XML and binary
round-trips of nested values, entity escaping, base64 data, dates
(including the Apple epoch and fractional seconds), UTF-16BE strings
and extended lengths, UIDs, negative and large integers, empty
containers, auto-detection, and malformed / cyclic / over-deep /
non-finite rejections.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `PlistValue` | enum | `Dict`, `Array`, `String`, `Integer`, `Real`, `Bool`, `Data`, `Date`, `Uid`; accessors and `equals` |
| `PlistError` | enum | `LimitExceeded`, `CyclicReference`, `InvalidFormat`; `describe()` |
| `MAX_PLIST_BYTES` / `MAX_PLIST_DEPTH` / `MAX_PLIST_OBJECTS` | consts | 16 MiB / 64 / 65,536 bounds |
| `parse` / `parse_plist` | fn | Auto-detecting parse from bytes |
| `parse_xml` | fn | XML parse from text |
| `parse_binary` / `parse_binary_plist` | fn | Binary parse from bytes |
| `to_xml` / `to_xml_plist` | fn | XML serialization |
| `to_binary` / `to_binary_plist` | fn | Binary serialization |
| `validate_plist_string` / `is_xml_forbidden_char` | fn | XML-1.0 text validation |
