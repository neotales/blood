# asn1

Strict ASN.1 DER encoding/decoding, OID, X.509 time, and RFC 7468 PEM for
Blood, with no dependencies beyond `std`. Built for X.509, PKCS#8, PKCS#10,
and PKCS#12 structures.

## Usage

```blood
// Encode a SEQUENCE { INTEGER 42, OID 1.2.840.113549 }.
let w = asn1.DerWriter.new()
w.write_u64(42)
w.write_oid([1u32, 2, 840, 113549])?
let body = asn1.encode_tlv(asn1.TAG_SEQUENCE, w.as_bytes())

let r = asn1.DerReader.new(body)
let inner = r.read_sequence()?
assert inner.read_u64()? == 42
assert inner.read_oid()? == [1u32, 2, 840, 113549]
inner.finish()?

// PEM-armour the bytes.
let pem = asn1.pem_encode("CERTIFICATE", body)
let block = asn1.pem_decode(pem)?
assert block.label == "CERTIFICATE"
assert block.bytes == body
```

## API

- **Tags & errors** (`asn1.blood`): `TAG_BOOLEAN` … `TAG_SET` constants,
  `context_explicit(n)` / `context_implicit(n)` for context-specific tag
  numbers 0–30, and the `Asn1Error` failure enum.
- **Writer** (`writer.blood`): `DerWriter` with `write_tlv`, `write_boolean`,
  `write_u64`, `write_integer_bytes`, `write_bit_string`, `write_octet_string`,
  `write_null`, `write_oid`, `write_utf8_string`, `write_printable_string`,
  `write_ia5_string`, `write_utc_time`, `write_generalized_time`,
  `write_x509_time`, `write_sequence`, `write_set`, `write_explicit`, and
  `write_implicit`; plus free helpers `encode_tlv(tag, body)` and
  `encode_sequence(f)`.
- **Reader** (`reader.blood`): `DerReader` cursor with `peek_tag`,
  `remaining`, `read_tlv`, `expect_tag`, `read_sequence` / `read_set` /
  `read_explicit` (nested sub-readers), typed primitive readers,
  `read_x509_time` (both UTCTime and GeneralizedTime), and `finish`.
- **PEM** (`pem.blood`): `PemBlock { label, bytes }`, `pem_encode`,
  `pem_decode` (single block), and `pem_decode_all` (bundles/chains).

## Strictness

The writer always emits canonical DER: minimal lengths, minimal INTEGER
magnitudes with a sign-prefix octet when needed, minimal base-128 OID arcs,
and zeroed BIT STRING tail bits. The reader rejects non-canonical input —
indefinite or non-minimal lengths, non-minimal INTEGERs, non-minimal OID
arcs, non-zero BIT STRING tail bits, non-canonical BOOLEAN/NULL, truncated
values, and (via `finish`) trailing bytes. Nested readers are limited to
64 levels (`DepthExceeded`).

Times follow RFC 5280: `write_x509_time` uses UTCTime for 1950–2049 and
GeneralizedTime otherwise, always as `…Z` UTC at whole-second precision.

PEM decoding accepts LF or CRLF, allows ASCII whitespace around blocks and
inside the base64 body, requires header/footer labels to match exactly, and
rejects any other text. Encoding wraps base64 at 64 columns with LF endings.

## Development

```sh
blood test
blood check
blood lint
```
