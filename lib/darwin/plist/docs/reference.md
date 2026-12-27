# neotales.darwin.plist reference

The package is a pure-Blood codec for Apple property lists: XML 1.0 plists and binary `bplist00` plists. Both parsers and both serializers run in memory with no I/O, and hostile inputs fail with `PlistError` rather than trapping.

## Interface

- `PlistValue` variants: `.Dict(Map<str, PlistValue>)`, `.Array(Vec<PlistValue>)`, `.String(str)`, `.Integer(i64)`, `.Real(f64)`, `.Bool(bool)`, `.Data(Vec<u8>)`, `.Date(f64)` (seconds since `2001-01-01T00:00:00Z`), and `.Uid(u64)`. Constructors: `new_dict(pairs)` and `new_array(items)`.
- Parsing: `parse(bytes)` (format-detecting), `parse_xml(text)`, and `parse_binary(bytes)`. Serializing: `to_xml(value)` and `to_binary(value)`.
- Accessors: `as_array`, `as_bool`, `as_data`, `as_date`, `as_dict`, `as_i64`, `as_real`, `as_str`, `as_uid`, `is_array`, `is_dict`, `get_key`, `get_string`, `get_i64`, `get_bool`, and `equals(a, b)`. String checks: `validate_plist_string(s)` and `is_xml_forbidden_char(cp)`.

## Platform access

Everything is pure Blood in memory: XML and binary parsing, serialization, entity decoding, and validation. There are no OS calls, no file access, and no platform branches. Bounds: input and output at `MAX_PLIST_BYTES`, nesting at `MAX_PLIST_DEPTH`, and binary objects at `MAX_PLIST_OBJECTS`.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| XML plist parse and serialize | Supported |
| Binary `bplist00` parse and serialize | Supported |
| Dict, array, string, integer, real, bool, data, date, and uid values | Supported |
| Non-finite reals (`NaN`, infinities) | rejected by both parsers and both serializers |
| Oversized, over-deep, cyclic, or malformed input | fails with `PlistError`, never a trap |

## Types and errors

- `PlistError` variants: `LimitExceeded(str)` (the payload names the bound exceeded), `CyclicReference`, and `InvalidFormat(str)` (a fixed reason: bad header, trailer, tag, entity, encoding, date, number, or structure). `PlistError.describe(err)` returns a short message.
- Caps: `MAX_PLIST_BYTES`, `MAX_PLIST_DEPTH`, and `MAX_PLIST_OBJECTS`.

A bad header, trailer, tag, entity, encoding, date, or number fails with `InvalidFormat`. A binary object graph with a reference cycle fails with `CyclicReference`. An input over a size, depth, or object-count bound fails with `LimitExceeded`.
