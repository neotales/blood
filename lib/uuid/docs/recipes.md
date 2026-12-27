# neotales.uuid recipes

## Parse text from any producer

```blood
let id = neotales.uuid.Uuid.parse("6fa459ea-ee8a-3ca4-894e-db77e160355e")?
assert id.version() == 3u8
assert id.variant().describe() == "rfc4122"
assert id.rfc_version() == .Some(.V3)
assert id.to_simple() == "6fa459eaee8a3ca4894edb77e160355e"
assert id.to_braced() == "{6fa459ea-ee8a-3ca4-894e-db77e160355e}"
assert id.as_bytes().len() == 16u64
```

Accepted forms: 36-character hyphenated, 32-character simple hex, braced (`{...}`), and `urn:uuid:` plus hyphenated. Failures are redacted: `UuidError.InvalidLength`, `.InvalidHex`, or `.InvalidFormat`, described by `UuidError.describe` without echoing the input. Whitespace is not trimmed, and lengths are byte lengths.

Build from bytes with `Uuid.from_bytes(bytes)` (exactly 16 octets, taken verbatim) or `Uuid.from_array(bytes)`; read back with `to_bytes()` (owned `Vec<u8>`) or `as_bytes()` (borrowed array, no allocation). `from_bytes` sets no version or variant bits.

## Generate random identifiers (v4)

```blood
provide { std.sys.Random.Fixed } {
    let id = neotales.uuid.Uuid.v4_from_bytes([0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8, 0u8])?
    assert id.version() == 4u8
}
```

`Uuid.v4()` draws from the OS CSPRNG (needs `std.sys.Random`) and fails with `RandomFailed` if entropy is refused; there is no insecure fallback. `v4_from_bytes` is the deterministic twin for tests and fails with `InvalidLength` unless exactly 16 octets are given.

## Generate name-based identifiers (v3 and v5)

```blood
assert neotales.uuid.Uuid.v5(neotales.uuid.NAMESPACE_DNS, b"www.example.com").to_hyphenated() == "2ed6657d-e927-568b-95e1-2665a8aea6a2"
assert neotales.uuid.Uuid.v3(neotales.uuid.NAMESPACE_DNS, b"www.example.com").to_hyphenated() == "5df41881-3aed-3515-88a7-2f4a814cf09e"
assert neotales.uuid.Uuid.v5(neotales.uuid.NAMESPACE_DNS, b"python.org") == neotales.uuid.Uuid.v5(neotales.uuid.NAMESPACE_DNS, b"python.org")
```

Namespaces: `NAMESPACE_DNS`, `NAMESPACE_URL`, `NAMESPACE_OID`, `NAMESPACE_X500`. Input is namespace octets followed by the name bytes; the name argument is a byte slice (`b"www.example.com"`). Version 5 streams SHA-1 without a heap copy of the input. Prefer v5 for new uses: MD5 in v3 is collision-broken and kept for compatibility.

## Generate time-ordered identifiers (v7)

```blood
provide { std.sys.Random.Fixed, std.sys.Clock.Fixed } {
    let id = neotales.uuid.Uuid.v7()?
    assert id.version() == 7u8
    assert id.timestamp_ms() == .Some(0u64)
}
```

`Uuid.v7()` needs `std.sys.Clock` and `std.sys.Random`, fails with `RandomFailed` or `InvalidTimestamp` (pre-epoch clock), and mints within one millisecond in generation order by the RFC 9562 Method 1 sequence described in the source. `Uuid.v7_from_parts(unix_ms, rand_bytes)` is the deterministic twin: exactly 10 random octets, timestamp at most `V7_MAX_UNIX_MS` (2^48 - 1).

For a strict per-generator guarantee across backward clock steps, keep one `V7Generator`:

```blood
provide { std.sys.Random.Fixed, std.sys.Clock.Fixed } {
    let gen = neotales.uuid.V7Generator.new()
    let first = gen.next()?
    let second = gen.next()?
    assert first < second
}
```

## Sentinels, ordering, and JSON

- `Uuid.nil()` is all zero octets; `Uuid.max()` is all `0xFF` octets. `is_nil()`, `is_max()`. The nil UUID reads version 0 and an NCS variant; the maximum reads version nibble 15 and a Future variant. Neither carries a real version, and `rfc_version()` returns `.None` for both.
- `Uuid` is ordered lexicographically by octet, so v7 values sort by timestamp then random bits. It is a usable `Map`/`Set` key, but `std.SecureMap` is preferred for keys controlled by an untrusted party, because plain map hashing is unseeded.
- `std.Json` encodes a `Uuid` as the canonical quoted hyphenated string and decodes with `Uuid.parse`; a missing member is an error, never a silent nil.
- Showing a `Uuid` writes the canonical lowercase hyphenated text, identical to `to_string()`.

## Supported versus not yet supported

| Supported | Not supported |
| --- | --- |
| v3, v4, v5, v7 generation (plus deterministic `_from_bytes` / `_from_parts` twins) | v1, v2, v6, v8 generation (they are recognized by `rfc_version()` only) |
| Parse hyphenated, simple, braced, URN forms | Whitespace-trimmed or otherwise padded text forms |
| Version and variant inspection, v7 timestamp extraction | A timestamp from a non-v7 or wrong-variant UUID (`timestamp_ms()` is `.None`) |
| `V7Generator` monotonic generation per generator | Cross-process monotonicity without a shared generator |
