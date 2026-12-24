# neotales.asn1

Strict ASN.1 DER encoding/decoding, OID, X.509 time, and RFC 7468 PEM for
Blood, with no dependencies beyond `std`. Built for X.509, PKCS#8, PKCS#10,
and PKCS#12 structures (including `TAG_BMP_STRING`, `TAG_ENUMERATED`, and
canonical SET OF ordering); it provides the DER/PEM primitives those formats
need, not the structures themselves.

## Install

This package lives at `lib/asn1` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood --path lib/asn1
```

Examples below are from a consuming package, so names carry the
`neotales.asn1.` prefix (as in `lib/x509`, which depends on this package).
Fallible calls use `?` inside functions declared
`fails { neotales.asn1.Asn1Error }`.

## Examples

**Encode a `SEQUENCE { INTEGER 42, OID 1.2.840.113549 }` and read it
back.** Nested readers must be finished, and the outer reader too —
`finish` is what rejects trailing bytes.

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

**Build nested structures with `encode_sequence`.** The closure runs
against a fresh writer whose output is wrapped in a `SEQUENCE`;
`write_sequence` then wraps that as the content of an outer one.

```blood
pub fn nested_value() -> u64 fails { neotales.asn1.Asn1Error } {
    let body = neotales.asn1.encode_sequence { mut w => w.write_u64(42) }
    let w = neotales.asn1.DerWriter.new()
    w.write_sequence(body)
    let der = w.into_vec()

    let r = neotales.asn1.DerReader.new(der)
    let outer = r.read_sequence()?
    let inner = outer.read_sequence()?
    let value = inner.read_u64()?
    inner.finish()?
    outer.finish()?
    r.finish()?
    value
}
// nested_value()? == 42
```

**Round-trip primitives.** `read_string` dispatches on the tag
(UTF8String, PrintableString, or IA5String); `read_bit_string` returns
`(bytes, unused_bits)`.

```blood
pub fn primitives() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_boolean(true)
    w.write_bit_string([0xA8u8], 3)?
    w.write_octet_string([1u8, 2, 3])
    w.write_utf8_string("héllo")
    w.write_printable_string("Hello, World 123")?
    w.write_ia5_string("user@example.com")?
    let bytes = w.into_vec()

    let r = neotales.asn1.DerReader.new(bytes)
    assert r.read_boolean()? == true
    let bits = r.read_bit_string()?
    assert bits.0 == [0xA8u8] && bits.1 == 3u8
    assert r.read_octet_string()? == [1u8, 2, 3]
    assert r.read_string()? == "héllo"
    assert r.read_string()? == "Hello, World 123"
    assert r.read_string()? == "user@example.com"
    r.finish()?
}
```

**Context-specific tags.** `write_explicit(0, …)` wraps already-encoded
DER in `[0]`; `write_implicit(1, …)` takes raw content octets for `[1]`.
Read them back with `read_explicit` and `expect_tag(context_implicit(1))`.

```blood
pub fn context_specific() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_explicit(0, neotales.asn1.encode_tlv(neotales.asn1.TAG_INTEGER, [42u8]))?
    w.write_implicit(1, [42u8])?
    let bytes = w.into_vec()

    let r = neotales.asn1.DerReader.new(bytes)
    let explicit = r.read_explicit(0)?
    assert explicit.read_u64()? == 42
    explicit.finish()?
    assert r.expect_tag(neotales.asn1.context_implicit(1))? == [42u8]
    r.finish()?
}
```

**X.509 times follow the RFC 5280 cutoff.** 1950–2049 encode as UTCTime,
everything else as GeneralizedTime, always `…Z` at whole-second
precision; `read_x509_time` returns `(year, month, day, hour, minute,
second)`.

```blood
pub fn x509_times() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_x509_time(2049, 12, 31, 23, 59, 59)?
    let utc = w.into_vec()
    assert utc[0] == neotales.asn1.TAG_UTC_TIME
    let r = neotales.asn1.DerReader.new(utc)
    let t = r.read_x509_time()?
    assert t.0 == 2049i32 && t.1 == 12u8 && t.2 == 31u8 && t.3 == 23u8

    let w2 = neotales.asn1.DerWriter.new()
    w2.write_x509_time(2050, 1, 1, 0, 0, 0)?
    let generalized = w2.into_vec()
    assert generalized[0] == neotales.asn1.TAG_GENERALIZED_TIME
    let r2 = neotales.asn1.DerReader.new(generalized)
    let t2 = r2.read_x509_time()?
    assert t2.0 == 2050i32 && t2.1 == 1u8 && t2.2 == 1u8
}
```

**PEM-armour DER, single blocks and chains.** `pem_decode` rejects a
second block; `pem_decode_all` reads a whole bundle. Handle one named
failure and let the rest propagate with `_ => ?`.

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

pub fn pem_label_or_empty(text: str) -> str fails { neotales.asn1.Asn1Error } {
    try { neotales.asn1.pem_decode(text)?.label } catch { neotales.asn1.Asn1Error.InvalidPem => "", _ => ? }
}
// pem_label_or_empty("junk")? == ""
```

## API overview

- **Tags & errors** (`src/asn1.blood`): `TAG_BOOLEAN`, `TAG_INTEGER`,
  `TAG_BIT_STRING`, `TAG_OCTET_STRING`, `TAG_NULL`, `TAG_OID`,
  `TAG_ENUMERATED`, `TAG_UTF8_STRING`, `TAG_PRINTABLE_STRING`,
  `TAG_IA5_STRING`, `TAG_UTC_TIME`, `TAG_GENERALIZED_TIME`,
  `TAG_BMP_STRING`, `TAG_SEQUENCE`, `TAG_SET`;
  `MAX_DEPTH` (64), `MAX_DOCUMENT_BYTES` and `MAX_PEM_DECODED_BYTES`
  (1 MiB), `MAX_PEM_BLOCKS` (64), `MAX_PEM_BUNDLE_BYTES` (4 MiB), and
  `MAX_PEM_RAW_BYTES` (6 MiB); `context_explicit(n)` /
  `context_implicit(n)` for context-specific tag numbers 0–30
  (constant-only, `requires n <= 30`), plus the non-trapping
  `context_explicit_checked(n)` / `context_implicit_checked(n)` that fail
  with `Asn1Error.InvalidTag`; and the `Asn1Error` failure enum
  (`@derive(Copy, Eq, std.Show)`) — `UnexpectedEof`, `InvalidTag`,
  `InvalidLength`, `NonCanonicalDer`, `TrailingBytes`, `InvalidOid`,
  `InvalidInteger`, `InvalidBitString`, `InvalidTime`, `InvalidString`,
  `InvalidPem`, `DepthExceeded`.
- **Writer** (`writer.blood`): `DerWriter.new()` / `with_capacity(cap)`,
  `as_bytes()`, `len()`, `is_empty()`, `into_vec()`; appenders
  `write_tlv`, `write_boolean`, `write_u64`, `write_i64(v)` (signed),
  `write_integer_bytes`, `write_enumerated(v)`, `write_bit_string(bytes,
  unused_bits) fails` (tail bits are zeroed, not rejected),
  `write_octet_string`, `write_null`, `write_oid(arcs) fails` and
  `write_oid_u64(arcs) fails` (full 64-bit arcs), `write_utf8_string`,
  `write_printable_string(s) fails`, `write_ia5_string(s) fails`,
  `write_bmp_string(s) fails`, `write_utc_time(…) fails`,
  `write_generalized_time(…) fails`, `write_x509_time(…) fails`,
  `write_sequence`, `write_set(body)` (caller keeps elements in canonical
  order), `write_set_of(elements)` (sorts complete encodings into X.690
  section 11.6 order), `write_explicit(tag_num, body) fails`,
  `write_implicit(tag_num, body) fails`, and closure builders
  `write_sequence_with(f)`, `write_set_with(f)`,
  `write_explicit_with(tag_num, f) fails`, `write_octet_string_with(f)`;
  free helpers `encode_tlv(tag, body) -> Vec<u8>`, `encode_sequence(f)`
  where `f` is `(mut DerWriter) -> ()`, and
  `encode_sequence_checked<E>(f)` for fallible closures.
- **Reader** (`reader.blood`): `DerReader.new(data)` (copies) /
  `from_vec(data)` (takes ownership); `peek_tag()`, `remaining()`,
  `is_empty()`, `depth()`, `read_tlv() -> (u8, Vec<u8>)` (framing only —
  see the depth caveat below), `read_exact_tlv()`, `expect_tag(tag)`,
  `read_sequence` / `read_set` / `read_explicit(tag_num)` and the
  depth-preserving `read_sequence_with_raw` / `read_set_with_raw` /
  `read_explicit_with_raw` (nested sub-reader plus the raw TLV bytes),
  typed readers `read_boolean`, `read_u64`, `read_i64`,
  `read_integer_unsigned`, `read_integer_bytes`, `read_enumerated`,
  `read_bit_string() -> (Vec<u8>, u8)`, `read_octet_string`, `read_null`,
  `read_oid() -> Vec<u32>`, `read_oid_u64() -> Vec<u64>`,
  `read_utf8_string` / `read_printable_string` / `read_ia5_string` /
  `read_bmp_string`, `read_string` (dispatches on tag), `read_utc_time` /
  `read_generalized_time` / `read_x509_time` (each returns
  `(i32, u8, u8, u8, u8, u8)`), and `finish()` — all failing with
  `Asn1Error` unless noted. Free helpers: `validate_der(data)` (whole-tree
  validation, see Strictness), `format_oid(arcs)` and `parse_oid(text)`
  for canonical dotted-decimal OID text.
- **PEM** (`pem.blood`): `PemBlock { label, bytes }` (plus
  `PemBlock.zeroize()` to scrub key material);
  `pem_encode(label, der)` (compatibility entry point: infallible,
  `requires der.len() >= 1`, assumes a valid label),
  `pem_encode_checked(label, der) fails` (validates the RFC 7468 label and
  `1 <= der.len() <= MAX_PEM_DECODED_BYTES`, failing with `InvalidPem`
  instead of trapping), `pem_encode_bundle(label, ders) fails`,
  `pem_decode(text) fails` (exactly one block),
  `pem_decode_expected(text, label) fails`, `pem_decode_der(text) fails`,
  `pem_decode_all(text) fails` (bundles/chains; mixed labels accepted),
  `pem_decode_all_expected(text, label) fails`, and
  `pem_decode_der_all(text) fails`.

## Strictness

The writer always emits canonical DER: minimal lengths, minimal INTEGER
magnitudes with a sign-prefix octet when needed, minimal base-128 OID arcs
(including full 64-bit arcs via `write_oid_u64`), zeroed BIT STRING tail
bits, and canonically ordered SET OF elements via `write_set_of` (`write_set`
takes pre-encoded content the caller must already have ordered). The reader
rejects non-canonical input — indefinite or non-minimal lengths, non-minimal
INTEGERs, non-minimal OID arcs, non-zero BIT STRING tail bits,
non-canonical BOOLEAN/NULL, truncated values, out-of-order SET elements
(`read_set`), and (via `finish`) trailing bytes. Nested readers are limited
to 64 levels (`DepthExceeded`).

**Depth caveat:** `read_tlv`/`expect_tag` check framing only and carry no
depth metadata, so descending with `read_tlv()` + `DerReader.new(...)`
resets the depth counter to 0. Prefer the depth-preserving
`read_sequence`/`read_set`/`read_explicit` (or `*_with_raw`) sub-readers.
For untrusted input, validate the whole tree up front with
`validate_der(data)`: one copy-free recursive pass that also checks
reserved universal tags, constructed/primitive consistency, primitive
content rules (BOOLEAN/INTEGER/ENUMERATED/BIT STRING/NULL/OID/strings/
times), SET ordering, the depth limit, and trailing bytes, and rejects
documents over `MAX_DOCUMENT_BYTES`. The multi-byte high-tag-number form
is rejected everywhere. One asymmetry to know: the writer's length helper
can emit length fields wider than the reader's 4-octet limit, but only for
buffers far larger than the documented caps.

Times follow RFC 5280: `write_x509_time` uses UTCTime for 1950–2049 and
GeneralizedTime otherwise, always as `…Z` UTC at whole-second precision.
`read_x509_time` also accepts a GeneralizedTime naming 1950–2049 (stricter
peers may reject it), and `read_ia5_string` accepts ISO 646 control
characters — stricter contexts must reject those at their own layer.

PEM decoding accepts LF or CRLF (bare CR is not a line ending), allows ASCII
whitespace around blocks and inside the base64 body, trims trailing spaces,
tabs, and CRs on BEGIN and END lines consistently in single blocks and
bundles alike, requires header/footer labels to match exactly, and rejects
any other text, non-ASCII whitespace, and non-canonical base64 (including
non-zero padding bits). Resource bounds are enforced before allocation:
raw text over `MAX_PEM_RAW_BYTES`, a decoded block over
`MAX_PEM_DECODED_BYTES`, more than `MAX_PEM_BLOCKS` blocks, or a bundle
decoding to over `MAX_PEM_BUNDLE_BYTES` all fail with `InvalidPem`.
Encoding wraps base64 at 64 columns with LF endings; use
`pem_encode_checked` for untrusted labels or payloads.

## Development

```sh
blood test lib/asn1
blood check lib/asn1
blood lint lib/asn1
```
