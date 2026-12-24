# neotales.uuid

RFC 9562 universally unique identifiers for Blood: a 16-octet `Uuid`
value with parsing and formatting in every standard text form,
name-based version 3 (MD5) and version 5 (SHA-1) UUIDs, random
version 4 UUIDs, and time-ordered version 7 UUIDs. Randomness comes
from the operating-system CSPRNG (`std.sys.Random`) with no insecure
fallback, following `vaeljs-builtins/src/uuid.rs` (VaelJS's
`vael:uuid`) for the version 4 / version 7 generation rules.

> **Pre-alpha, unaudited.** Blood is pre-alpha with no compatibility
> guarantees before 1.0, and Blood's crypto is unaudited. Do not use
> this package in production or for secrets exposed to timing or
> cache observers. Version 3 uses MD5 and is kept for compatibility;
> prefer version 5 for new name-based identifiers.

## Install

This package lives at `lib/uuid` in the `neotales/blood` workspace:

```blood
Package {
    name: "my.app"
    deps: [
        Dep { name: "neotales.uuid" }
    ]
}
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/uuid`.
Call its items with the `neotales.uuid.` prefix, as in the examples
below.

## Examples

The snippets assume a `test` block or a function that propagates
failures with `?`. Functions that generate random UUIDs declare
`needs { std.sys.Random }` (and `std.sys.Clock` for version 7);
tests provide deterministic doubles (`std.sys.Random.Fixed`,
`std.sys.Clock.Fixed`) at the root.

### 1. Parse and format

`parse` accepts the canonical 36-character hyphenated form, the
32-character simple hex form, the braced form, and the
`urn:uuid:` form, case-insensitively for hex digits and for the
URN prefix. Formatting always emits lowercase hyphenated text
unless asked otherwise.

```blood
let u = neotales.uuid.Uuid.parse("6fa459ea-ee8a-3ca4-894e-db77e160355e")?
assert u.version() == 3u8
assert u.variant() == neotales.uuid.UuidVariant.Rfc4122
assert u.to_string() == "6fa459ea-ee8a-3ca4-894e-db77e160355e"
assert u.to_upper() == "6FA459EA-EE8A-3CA4-894E-DB77E160355E"
assert u.to_simple() == "6fa459eaee8a3ca4894edb77e160355e"
assert u.to_urn() == "urn:uuid:6fa459ea-ee8a-3ca4-894e-db77e160355e"
assert u.to_braced() == "{6fa459ea-ee8a-3ca4-894e-db77e160355e}"
assert neotales.uuid.Uuid.parse("URN:UUID:6FA459EA-EE8A-3CA4-894E-DB77E160355E")? == u
assert neotales.uuid.Uuid.from_bytes(u.to_bytes())? == u
```

### 2. Name-based UUIDs (versions 5 and 3)

`v5` hashes the namespace octets followed by the name with SHA-1;
`v3` is the same construction with MD5. Both are deterministic and
set version and variant bits. The vectors below are the classic
RFC 4122 §4.3 examples for the DNS namespace (as documented for
Python's `uuid3`/`uuid5`):

```blood
let v5 = neotales.uuid.Uuid.v5(neotales.uuid.NAMESPACE_DNS, b"python.org")
assert v5.to_hyphenated() == "886313e1-3b8a-5372-9b90-0c9aee199e5d"
let v3 = neotales.uuid.Uuid.v3(neotales.uuid.NAMESPACE_DNS, b"python.org")
assert v3.to_hyphenated() == "6fa459ea-ee8a-3ca4-894e-db77e160355e"
assert v5.version() == 5u8 && v3.version() == 3u8
```

> **Digest source note:** `v5` streams through `std.crypto.Sha1`
> and `v3` calls `std.crypto.md5` directly; `neotales.crypto`
> exposes no SHA-1 or MD5 entry point of its own, so this package
> declares no dependency on it.

### 3. Random UUIDs (version 4)

`v4` draws 16 bytes from the OS CSPRNG and fails with
`UuidError.RandomFailed` — producing no UUID — if entropy is
unavailable. `v4_from_bytes` is its deterministic twin for tests.
The vector is the RFC 9562 Appendix A.3 example, before the
version/variant overwrite:

```blood
let raw: [u8; 16] = [0x91, 0x91, 0x08, 0xf7, 0x52, 0xd1, 0x33, 0x20, 0x9b, 0xac, 0xf8, 0x47, 0xdb, 0x41, 0x48, 0xa8]
assert neotales.uuid.Uuid.v4_from_bytes(raw)?.to_hyphenated() == "919108f7-52d1-4320-9bac-f847db4148a8"

provide { std.sys.Random.Fixed } {
    let u = neotales.uuid.Uuid.v4()?
    assert u.version() == 4u8
    assert u.variant() == neotales.uuid.UuidVariant.Rfc4122
}
```

In an application, declare `needs { std.sys.Random }` on the
calling function and provide the real layer at the root.

### 4. Time-ordered UUIDs (version 7)

`v7` embeds the current wall-clock millisecond timestamp in its
first 48 bits plus 74 CSPRNG bits, so values sort by creation
time. Anyone holding the ID can read that timestamp — use `v4`
for identifiers exposed to untrusted parties. `v7_from_parts` is
the deterministic twin; the vector is the RFC 9562 Appendix A.6
example (timestamp `0x017f22e279b0`, random octets
`ccc398c4dc0c0c07398f` before masking):

```blood
let rand: [u8; 10] = [0xcc, 0xc3, 0x98, 0xc4, 0xdc, 0x0c, 0x0c, 0x07, 0x39, 0x8f]
let u = neotales.uuid.Uuid.v7_from_parts(0x017f22e279b0u64, rand)?
assert u.to_hyphenated() == "017f22e2-79b0-7cc3-98c4-dc0c0c07398f"
assert u.timestamp_ms() == .Some(1645557742000u64)

let earlier = neotales.uuid.Uuid.v7_from_parts(1000u64, [0xFFu8; 10])?
let later = neotales.uuid.Uuid.v7_from_parts(1001u64, [0u8; 10])?
assert earlier < later
```

Generation order *is* maintained within a single millisecond
(RFC 9562 §6.2 Method 1): `v7()` derives `rand_a` and the high
bits of `rand_b` from the process-atomic monotonic sequence
(`std.sync.next_unique_id`), so two calls in the same millisecond
sort in call order. For a strict guarantee across arbitrary
backward wall-clock jumps, keep a `V7Generator` (an atomic packed
timestamp-plus-counter state) and call `next` on it:

```blood
let gen = neotales.uuid.V7Generator.new() // needs { std.sys.Clock, std.sys.Random } at the caller
let first = gen.next()?
let second = gen.next()?
assert first < second
```

```blood
provide { std.sys.Random.Fixed, std.sys.Clock.Fixed } {
    let u = neotales.uuid.Uuid.v7()?
    assert u.version() == 7u8
    assert u.timestamp_ms() == .Some(0u64) // Clock.Fixed pins the epoch
}
```

`v7_from_parts` fails with `UuidError.InvalidTimestamp` above
`V7_MAX_UNIX_MS` (`2^48 - 1`) and with `UuidError.InvalidLength`
unless exactly 10 random octets are given; `v7()` fails the same
way for a pre-epoch or out-of-range wall clock.

### 5. Nil, max, namespaces, and map keys

```blood
assert neotales.uuid.Uuid.nil().to_hyphenated() == "00000000-0000-0000-0000-000000000000"
assert neotales.uuid.Uuid.max().to_hyphenated() == "ffffffff-ffff-ffff-ffff-ffffffffffff"
assert neotales.uuid.NAMESPACE_URL.to_hyphenated() == "6ba7b811-9dad-11d1-80b4-00c04fd430c8"
assert neotales.uuid.NAMESPACE_OID.to_hyphenated() == "6ba7b812-9dad-11d1-80b4-00c04fd430c8"
assert neotales.uuid.NAMESPACE_X500.to_hyphenated() == "6ba7b814-9dad-11d1-80b4-00c04fd430c8"

let counts: Map<neotales.uuid.Uuid, u64> = Map.new()
counts.insert(neotales.uuid.Uuid.nil(), 1u64)
assert counts.get(neotales.uuid.Uuid.nil())? == 1u64
```

`Map`/`Set` hash keys without a seed, so UUIDs supplied by an
untrusted party should key a `std.SecureMap<Uuid, V>` instead.

## API overview

- **Value** — `Uuid` wraps `[u8; 16]`, derives `Copy`, `Eq`, `Ord`,
  and `Hash`; `std.Show` is implemented manually and prints the
  canonical lowercase hyphenated text (so `"${u}" == u.to_string()`),
  `std.Default` is the nil UUID, and `std.Json` encodes/decodes the
  quoted canonical string (a missing member is an error, never a
  silent nil). Byte order is the sort order (version 7 values sort
  by timestamp, then `rand_a`/`rand_b`).
- **Constants** — `Uuid.nil()`, `Uuid.max()`, `NAMESPACE_DNS`,
  `NAMESPACE_URL`, `NAMESPACE_OID`, `NAMESPACE_X500`,
  `V7_MAX_UNIX_MS` (`2^48 - 1`).
- **Constructors** — `from_bytes([u8])` and `from_array([u8; 16])`
  (verbatim octets), `parse(str)` (hyphenated, simple, braced, and
  `urn:uuid:` forms), `v4()` / `v4_from_bytes([u8])`,
  `v7()` / `v7_from_parts(u64, [u8])`, `V7Generator.new()` /
  `V7Generator.next()` (strict RFC 9562 §6.2 Method 1 monotonicity
  with caller-owned atomic state), `v3(namespace, name)`,
  `v5(namespace, name)`. All but `from_array`, `v3`, and `v5` fail
  with `UuidError`; `v4` needs `{ std.sys.Random }` and `v7` needs
  `{ std.sys.Clock, std.sys.Random }`.
- **Formatting** — `to_string()` / `to_hyphenated()` (lowercase
  canonical), `to_upper()`, `to_simple()` (32 hex), `to_urn()`,
  `to_braced()`, `to_bytes()` (`Vec<u8>`; prefer the allocation-free
  `as_bytes()` (`[u8; 16]`) on hot paths).
- **Inspection** — `version()` (raw octet-6 high nibble),
  `rfc_version()` (`Option<UuidVersion>`, `.Some` only for the
  `Rfc4122` variant), `variant()`
  (`UuidVariant.Ncs` / `.Rfc4122` / `.Microsoft` / `.Future`),
  `is_nil()`, `is_max()`, `timestamp_ms()` (`Option<u64>`, only for
  version 7 with the `Rfc4122` variant).
- **Errors** — `UuidError.InvalidLength`, `.InvalidHex`,
  `.InvalidFormat`, `.InvalidTimestamp`, `.RandomFailed`, each
  with a secret-free `describe()`. Parse failures never echo the
  rejected input.

## Layout

- `src/uuid.blood` — the whole implementation.
- `src/uuid_tests.blood` — known-answer tests: the RFC 9562
  Appendix A.3 version 4 and A.6 version 7 examples, Appendix
  A.2 (version 3) and A.4 (version 5) `www.example.com` vectors,
  RFC 4122 §4.3 name-based vectors for versions 3 and 5
  (DNS/URL/OID/X500 namespaces, empty names), parse/format
  round-trips and rejection cases (including multi-byte UTF-8 at
  matching byte lengths), version/variant boundaries, version 7
  timestamp extraction and monotonic sort order, `RandomFailed` /
  `InvalidTimestamp` error paths, `std.Show` / `std.Json` /
  `std.Default` behaviour, and `Map`/`Set` key behaviour.

## Test

```sh
blood test lib/uuid
blood check lib/uuid
blood lint lib/uuid
```

## License

MIT (see repository `LICENSE.md`).
