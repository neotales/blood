# Reference and recipes

This page is the API reference for `neotales.asn1`: strict ASN.1 DER encoding and decoding, with OID, X.509 time, and RFC 7468 PEM support. DER is the canonical, definite-length encoding. This package is strict: `finish()` rejects trailing bytes, lengths are checked, and oversized documents fail against the exported caps.

## Limits

| Constant | Value | Meaning |
| --- | --- | --- |
| `MAX_DEPTH` | 64 | Maximum nesting depth for constructed values. |
| `MAX_DOCUMENT_BYTES` | 1,048,576 (1 MiB) | Maximum DER document size accepted by readers. |
| `MAX_PEM_DECODED_BYTES` | 1,048,576 (1 MiB) | Maximum decoded bytes per PEM block. |
| `MAX_PEM_BLOCKS` | 64 | Maximum blocks in a PEM bundle. |
| `MAX_PEM_BUNDLE_BYTES` | 4,194,304 (4 MiB) | Maximum total bundle text size. |
| `MAX_PEM_RAW_BYTES` | 6,291,456 (6 MiB) | Maximum raw PEM input size. |

Errors are `Asn1Error` values. Tag numbers for context-specific forms are limited to 0 to 30 by `context_explicit` / `context_implicit` (which carry a `requires n <= 30` precondition) and by the checked variants `context_explicit_checked` / `context_implicit_checked`, which fail with `Asn1Error` instead.

## Tags

Universal tag constants exported by the package:

| Constant | Tag | Meaning |
| --- | --- | --- |
| `TAG_BOOLEAN` | 1 | BOOLEAN |
| `TAG_INTEGER` | 2 | INTEGER |
| `TAG_BIT_STRING` | 3 | BIT STRING |
| `TAG_OCTET_STRING` | 4 | OCTET STRING |
| `TAG_NULL` | 5 | NULL |
| `TAG_OID` | 6 | OBJECT IDENTIFIER |
| `TAG_UTF8_STRING` | 12 | UTF8String |
| `TAG_SEQUENCE` | 16 | SEQUENCE |
| `TAG_SET` | 17 | SET |
| `TAG_PRINTABLE_STRING` | 19 | PrintableString |
| `TAG_IA5_STRING` | 22 | IA5String |
| `TAG_UTC_TIME` | 23 | UTCTime |
| `TAG_GENERALIZED_TIME` | 24 | GeneralizedTime |
| `TAG_ENUMERATED` | 10 | ENUMERATED |
| `TAG_BMP_STRING` | 30 | BMPString |

Context-specific tags come from `context_explicit(n)` (constructed `[n]`, tag byte `0xA0 + n`) and `context_implicit(n)` (primitive `[n]`, tag byte `0x80 + n`), for `n` in 0 to 30.

## Writing DER

`DerWriter` accumulates encoded values. `DerWriter.new()` and `DerWriter.with_capacity(cap)` create one; `len`, `is_empty`, `as_bytes` (borrowed view), and `into_vec` (consuming) read it back.

Primitive writers (each appends one complete TLV):

| Writer | Signature notes |
| --- | --- |
| `write_boolean(v)` | DER TRUE is `0xFF`, FALSE is `0x00`. |
| `write_u64(v)`, `write_i64(v)` | INTEGER with minimal two's-complement encoding. |
| `write_integer_bytes(big_endian_unsigned)` | INTEGER from unsigned big-endian bytes. |
| `write_enumerated(v)` | ENUMERATED from an `i64`. |
| `write_bit_string(bytes, unused_bits)` | Fails with `Asn1Error` when `unused_bits` is outside 0 to 7. |
| `write_octet_string(bytes)` | OCTET STRING. |
| `write_null()` | NULL (empty content). |
| `write_oid(arcs)` | OBJECT IDENTIFIER from `u32` arcs. `write_oid_u64(arcs)` takes `u64` arcs. |
| `write_utf8_string(s)` | UTF8String. |
| `write_printable_string(s)` | PrintableString; fails on characters outside the PrintableString set. |
| `write_ia5_string(s)` | IA5String; fails on non-ASCII input. |
| `write_bmp_string(s)` | BMPString (UTF-16BE); fails on characters outside the BMP. |
| `write_utc_time(year, month, day, hour, minute, second)` | UTCTime. Validates ranges and leap years; fails with `Asn1Error`. |
| `write_generalized_time(...)` | GeneralizedTime; same validation. |
| `write_x509_time(...)` | UTCTime for years 1950 to 2049, GeneralizedTime after that, always UTC (`Z`) at whole-second precision. |
| `write_tlv(tag, body)` | Raw tag plus length-prefixed body. |
| `write_explicit(tag_num, body)` | Constructed context `[tag_num]` wrapping `body`. Fails when `tag_num` is above 30. |
| `write_implicit(tag_num, body)` | Primitive context `[tag_num]` with raw `body`. Fails when `tag_num` is above 30. |

Constructed writers:

| Writer | Behaviour |
| --- | --- |
| `write_sequence(body)` | SEQUENCE wrapping pre-encoded `body` bytes. |
| `write_set(body)` | SET wrapping pre-encoded `body` bytes. |
| `write_set_of(elements)` | SET from a list of complete TLVs. |
| `write_sequence_with(f)` | Calls `f` with a nested writer and wraps its output. |
| `write_set_with(f)` | Same for SET. |
| `write_explicit_with(tag_num, f)` | Explicit context tag built through a nested writer callback. |
| `write_octet_string_with(f)` | OCTET STRING built through a nested writer callback. |

Free functions: `encode_tlv(tag, body)` builds a single TLV; `encode_sequence(f)` builds a SEQUENCE through a writer callback; `encode_sequence_checked(f)` propagates a caller error type from the callback.

## Reading DER

`DerReader` walks a byte slice. `DerReader.new(data)` borrows the input; `DerReader.from_vec(data)` takes ownership. `remaining`, `is_empty`, `depth`, and `peek_tag` inspect state without consuming. `finish()` fails with `Asn1Error` when bytes remain, which is how trailing garbage is rejected at every nesting level: finish the inner readers, then the outer reader.

Primitive readers:

| Reader | Returns |
| --- | --- |
| `read_boolean()` | `bool`. Rejects non-DER boolean encodings. |
| `read_u64()`, `read_i64()` | INTEGER as `u64` / `i64`. `read_u64` rejects negative values. |
| `read_integer_bytes()` | Raw INTEGER content bytes. |
| `read_integer_unsigned()` | INTEGER content as unsigned bytes. |
| `read_enumerated()` | `i64`. |
| `read_bit_string()` | `(bytes, unused_bits)`. |
| `read_octet_string()` | Content bytes. |
| `read_null()` | `()`; fails on non-empty content. |
| `read_oid()` | `Vec<u32>` arcs. `read_oid_u64()` returns `Vec<u64>` arcs. |
| `read_utf8_string()`, `read_printable_string()`, `read_ia5_string()`, `read_bmp_string()` | `str` values with charset validation. |
| `read_string()` | Selects the string reader from the tag (UTF8String, PrintableString, IA5String, BMPString). |
| `read_utc_time()`, `read_generalized_time()`, `read_x509_time()` | `(year: i32, month, day, hour, minute, second)` tuples. `read_x509_time` accepts either time form. |
| `read_tlv()` | `(tag, content_bytes)` for any single-byte tag. `read_exact_tlv()` is the same without length relaxation. |

Constructed readers return a nested `DerReader` over the content bytes:

| Reader | Extra form |
| --- | --- |
| `read_sequence()`, `read_set()` | `read_sequence_with_raw()` / `read_set_with_raw()` also return the raw content bytes. |
| `read_explicit(tag_num)` | `read_explicit_with_raw(tag_num)` also returns the raw content bytes. |
| `expect_tag(tag)` | Returns the content bytes of the next value when its tag matches. |

`validate_der(data)` checks that a whole buffer is well-formed DER without decoding values. `format_oid(arcs)` renders arcs as a dotted string; `parse_oid(text)` parses one back. Both fail with `Asn1Error` on malformed input.

DER strictness notes:

- Lengths must be definite and minimal; indefinite-length encoding is rejected.
- INTEGERs must be minimally encoded.
- BOOLEAN TRUE must be `0xFF`.
- String charsets are validated (PrintableString set, IA5 ASCII range, UTF-8 validity, BMP range).

## PEM (RFC 7468)

`pem_encode(label, der)` writes a labeled block with 64-character base64 lines and a trailing newline. `pem_encode_checked(label, der)` validates the label and non-empty input. `pem_encode_bundle(label, ders)` writes several DER values under one label.

| Function | Behaviour |
| --- | --- |
| `pem_decode(text)` | Parses exactly one block. A second block is an error. Returns `PemBlock { label, bytes }`. |
| `pem_decode_expected(text, expected_label)` | One block with a required label. |
| `pem_decode_der(text)` | One block, bytes only. |
| `pem_decode_all(text)` | Every block in a bundle (up to `MAX_PEM_BLOCKS`). |
| `pem_decode_all_expected(text, expected_label)` | Bundle with a required label on every block. |
| `pem_decode_der_all(text)` | Bundle, bytes only. |

`PemBlock.zeroize(mut block)` zeroes the decoded bytes in place. Bundle sizes are capped (`MAX_PEM_BUNDLE_BYTES`, `MAX_PEM_RAW_BYTES`, `MAX_PEM_DECODED_BYTES`).

## Recipes

Encode a sequence and read it back. Call `finish()` on the nested reader and on the outer reader:

```blood
pub fn sequence_round_trip() -> Vec<u8> fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_u64(42)
    w.write_oid([1u32, 2, 840, 113549])?
    let body = neotales.asn1.encode_tlv(neotales.asn1.TAG_SEQUENCE, w.as_bytes())

    let r = neotales.asn1.DerReader.new(body)
    let inner = r.read_sequence()?
    assert inner.read_u64()? == 42
    assert inner.read_oid()? == [1u32, 2, 840, 113549]
    inner.finish()?
    r.finish()?
    body
}
```

Round trip primitives and context-specific tags. `read_string` selects the string reader from the tag:

```blood
pub fn primitives() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_boolean(true)
    w.write_bit_string([0xA8u8], 3)?
    w.write_octet_string([1u8, 2, 3])
    w.write_utf8_string("hello")
    w.write_printable_string("Hello, World 123")?
    w.write_ia5_string("user@example.com")?
    w.write_explicit(0, neotales.asn1.encode_tlv(neotales.asn1.TAG_INTEGER, [42u8]))?
    w.write_implicit(1, [42u8])?
    let bytes = w.into_vec()

    let r = neotales.asn1.DerReader.new(bytes)
    assert r.read_boolean()? == true
    let bits = r.read_bit_string()?
    assert bits.0 == [0xA8u8] && bits.1 == 3u8
    assert r.read_octet_string()? == [1u8, 2, 3]
    assert r.read_string()? == "hello"
    assert r.read_string()? == "Hello, World 123"
    assert r.read_string()? == "user@example.com"
    let explicit = r.read_explicit(0)?
    assert explicit.read_u64()? == 42
    explicit.finish()?
    assert r.expect_tag(neotales.asn1.context_implicit(1))? == [42u8]
    r.finish()?
}
```

Build nested structures with writer callbacks instead of manual byte concatenation:

```blood
pub fn nested() -> Vec<u8> fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_sequence_with(|mut inner| {
        inner.write_u64(7)
        inner.write_utf8_string("seven")
    })
    let bytes = w.into_vec()
    let r = neotales.asn1.DerReader.new(bytes)
    let seq = r.read_sequence()?
    assert seq.read_u64()? == 7
    assert seq.read_utf8_string()? == "seven"
    seq.finish()?
    r.finish()?
    bytes
}
```

Validate a buffer before handing it to a stricter parser:

```blood
pub fn check(data: [u8]) -> () fails { neotales.asn1.Asn1Error } {
    neotales.asn1.validate_der(data)?
}
```

X.509 times: years 1950 to 2049 encode as UTCTime, later years as GeneralizedTime, always UTC (`Z`) at whole second precision. `read_x509_time` accepts either form:

```blood
pub fn x509_time() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_x509_time(2049, 12, 31, 23, 59, 59)?
    let utc = w.into_vec()
    assert utc[0] == neotales.asn1.TAG_UTC_TIME
    let r = neotales.asn1.DerReader.new(utc)
    let t = r.read_x509_time()?
    assert t.0 == 2049i32 && t.1 == 12u8 && t.2 == 31u8 && t.3 == 23u8
    r.finish()?
}
```

OIDs as dotted strings, for logging and configuration files:

```blood
pub fn oid_text() -> () fails { neotales.asn1.Asn1Error } {
    let arcs = neotales.asn1.parse_oid("1.2.840.113549")?
    assert neotales.asn1.format_oid(arcs)? == "1.2.840.113549"
}
```

PEM bundles: `pem_decode` rejects a second block; `pem_decode_all` reads a whole bundle:

```blood
pub fn pem_chain() -> () fails { neotales.asn1.Asn1Error } {
    let leaf = neotales.asn1.encode_tlv(neotales.asn1.TAG_SEQUENCE, [])
    let root = neotales.asn1.encode_tlv(neotales.asn1.TAG_SEQUENCE, [0x02u8, 0x01, 0x2A])
    let chain = neotales.asn1.pem_encode("CERTIFICATE", leaf)
    chain.push(neotales.asn1.pem_encode("CERTIFICATE", root))

    let blocks = neotales.asn1.pem_decode_all(chain)?
    assert blocks.len() == 2u64
    assert blocks[0].label == "CERTIFICATE"
    assert blocks[1].bytes == [0x30u8, 0x03, 0x02, 0x01, 0x2A]

    let single = neotales.asn1.pem_decode(neotales.asn1.pem_encode("CERTIFICATE", blocks[0].bytes))?
    assert single.bytes == blocks[0].bytes
}
```

Encode a bundle in one call with `pem_encode_bundle(label, ders)`, and decode with a required label via `pem_decode_all_expected`. Wipe decoded secret material with `PemBlock.zeroize()` when the bytes are sensitive, for example private keys.
