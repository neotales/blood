# neotales.darwin.plist recipes

Nothing to wire: the package is pure functions on `PlistValue`. Call `parse` for either format, or `parse_xml` and `parse_binary` to pin a format, and `to_xml` or `to_binary` to serialize.

## Parse XML text

`parse_xml` takes `str`. Entity references and numeric character references decode, and XML-forbidden characters in strings fail validation.

```blood
pub fn from_xml(text: str) -> neotales.darwin.plist.PlistValue fails { neotales.darwin.plist.PlistError } {
    neotales.darwin.plist.parse_xml(text)?
}
```

## Parse either format from bytes

`parse` takes `[u8]` and detects the `bplist00` header. A binary document with a reference cycle fails with `PlistError.CyclicReference`.

```blood
pub fn from_bytes(bytes: [u8]) -> neotales.darwin.plist.PlistValue fails { neotales.darwin.plist.PlistError } {
    neotales.darwin.plist.parse(bytes)?
}

pub fn from_binary(bytes: [u8]) -> neotales.darwin.plist.PlistValue fails { neotales.darwin.plist.PlistError } {
    neotales.darwin.plist.parse_binary(bytes)?
}
```

## Read dict entries with typed accessors

`get_string`, `get_i64`, and `get_bool` return `Option` values; `get_key` returns the raw child. All return `None` on a missing key or a type mismatch.

```blood
pub fn label_of(value: neotales.darwin.plist.PlistValue) -> Option<str> {
    value.get_string("Label")
}

pub fn count_of(value: neotales.darwin.plist.PlistValue) -> Option<i64> {
    value.get_i64("Count")
}
```

## Project any variant with `as_*` accessors

`as_str`, `as_i64`, `as_real`, `as_bool`, `as_data`, `as_date`, `as_uid`, `as_array`, and `as_dict` each return `None` for other variants. `is_dict` and `is_array` test the container variants.

```blood
pub fn stamp(value: neotales.darwin.plist.PlistValue) -> Option<f64> {
    value.as_date()
}
```

## Build a document and serialize it

`new_dict` takes `(str, PlistValue)` pairs and `new_array` takes items. Dates are seconds since the Apple epoch (`2001-01-01T00:00:00Z`). Non-finite reals are rejected by both serializers.

```blood
pub fn build() -> () fails { neotales.darwin.plist.PlistError } {
    let value = neotales.darwin.plist.PlistValue.new_dict([
        ("Name", .String("worker")),
        ("Count", .Integer(-7i64)),
        ("When", .Date(0.5f64)),
        ("Blob", .Data([104u8, 101u8, 108u8, 108u8, 111u8])),
    ])
    let xml = neotales.darwin.plist.to_xml(value)?
    let binary = neotales.darwin.plist.to_binary(value)?
}
```

## Compare values and validate strings

`PlistValue.equals(a, b)` compares deeply. `validate_plist_string(s)` and `is_xml_forbidden_char(cp)` check text for XML validity before you build a value by hand.

```blood
pub fn same(a: neotales.darwin.plist.PlistValue, b: neotales.darwin.plist.PlistValue) -> bool {
    neotales.darwin.plist.PlistValue.equals(a, b)
}

pub fn check_text(s: str) -> () fails { neotales.darwin.plist.PlistError } {
    neotales.darwin.plist.validate_plist_string(s)?
}
```
