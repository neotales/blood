# neotales.asn1

Strict ASN.1 DER encoding and decoding, with OID, X.509 time, and RFC 7468 PEM support for Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/asn1 --name neotales.asn1
```

## What you can do

**Encode a sequence and read it back.** 🧱 Call `finish()` on nested readers and on the outer reader. `finish` rejects trailing bytes.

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

**Round trip primitives and context-specific tags.** 🔖 `read_string` selects the string reader from the tag. `read_bit_string` returns the bytes and the unused bit count.

```blood
pub fn primitives() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_boolean(true)
    w.write_bit_string([0xA8u8], 3)?
    w.write_octet_string([1u8, 2, 3])
    w.write_utf8_string("héllo")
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
    assert r.read_string()? == "héllo"
    assert r.read_string()? == "Hello, World 123"
    assert r.read_string()? == "user@example.com"
    let explicit = r.read_explicit(0)?
    assert explicit.read_u64()? == 42
    explicit.finish()?
    assert r.expect_tag(neotales.asn1.context_implicit(1))? == [42u8]
    r.finish()?
}
```

**Apply X.509 times and PEM armour.** 🕐 Years 1950 to 2049 encode as UTCTime and later years as GeneralizedTime, always in UTC (`Z`) at whole second precision. `pem_decode` rejects a second block and `pem_decode_all` reads a whole bundle.

```blood
pub fn pem_chain() -> () fails { neotales.asn1.Asn1Error } {
    let w = neotales.asn1.DerWriter.new()
    w.write_x509_time(2049, 12, 31, 23, 59, 59)?
    let utc = w.into_vec()
    assert utc[0] == neotales.asn1.TAG_UTC_TIME
    let r = neotales.asn1.DerReader.new(utc)
    let t = r.read_x509_time()?
    assert t.0 == 2049i32 && t.1 == 12u8 && t.2 == 31u8 && t.3 == 23u8
    r.finish()?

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

**Read the reference.** 📚 [Reference and recipes](docs/reference-and-recipes.md) documents every reader, writer, tag, limit, and PEM helper, with pasteable Blood snippets for nested structures, X.509 times, OIDs, and PEM bundles.

## Licence

[MIT](../../LICENSE.md)
