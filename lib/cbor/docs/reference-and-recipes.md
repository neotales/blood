# Reference and recipes

This page is the API reference for `neotales.cbor`: a strict RFC 8949 CBOR codec with deterministic encoding, resource limits, and RFC 9052/9053 COSE public keys. The decoder rejects indefinite-length items, reserved additional information, invalid UTF-8, duplicate map keys, and trailing bytes (in `decode`); see [Limits](#limits).

## Values

`CborValue` is one decoded data item. Major type 1 stores `Negative(n)` for the value `-1 - n`, covering `-2^64 ..= -1` exactly.

| Variant | Major type | Meaning |
| --- | --- | --- |
| `Unsigned(u64)` | 0 | Unsigned integer |
| `Negative(u64)` | 1 | `-1 - n` |
| `Bytes(Vec<u8>)` | 2 | Byte string |
| `Text(str)` | 3 | Text string (UTF-8 validated) |
| `Array(Vec<CborValue>)` | 4 | Array |
| `Map(Vec<(CborValue, CborValue)>)` | 5 | Map as pairs, in wire order when decoded |
| `Tag { tag, value }` | 6 | Tagged item; `value` is `Box<CborValue>` |
| `Bool(bool)` | 7 | Simple 20/21 |
| `Null` | 7 | Simple 22 |
| `Undefined` | 7 | Simple 23 |
| `Float(f64)` | 7 | Half/single/double, widened to `f64` |

Simple values with no variant above (unassigned values and `simple(n)` for `n >= 32`) fail with `UnsupportedSimpleValue`. Float NaNs decode to an `f64` NaN; compare with `std.f64.is_nan`, not equality.

## Limits

`CborLimits` carries the decoder caps plus the canonical switch. `new()` — and a bare `CborLimits {}` — give the defaults; spread to override one field:

```blood
let strict = neotales.cbor.CborLimits { max_depth: 8, ..neotales.cbor.CborLimits.new() }
```

| Field | Default | Meaning |
| --- | --- | --- |
| `max_depth` | 64 | Nesting depth of arrays, maps, and tags (a top-level scalar is depth 0) |
| `max_items` | 65536 | Per-container declared length and total document item count |
| `max_bytes` | 16777216 | Whole input size and each byte/text body size |
| `require_canonical` | false | Reject non-minimal/non-deterministic encodings (below) |

## Decoding

| Function | Behaviour |
| --- | --- |
| `decode(bytes) -> CborValue` | One item under default limits; trailing bytes fail |
| `decode_with_limits(bytes, limits) -> CborValue` | Same, with caller limits |
| `decode_prefix(bytes) -> (CborValue, u64)` | One item from the front, plus bytes consumed |
| `decode_prefix_with_limits(bytes, limits) -> (CborValue, u64)` | Prefix form with caller limits |

Errors are `CborError` values; `CborError.describe` gives a secret-free one-line description. Duplicate map keys are detected by canonical key encoding, so `01` and `18 01` as keys in one map collide. With `require_canonical`, the decoder also rejects non-minimal heads (`18 00` for 0), non-shortest floats (`FB 3FF0...` for 1.0), NaNs other than `F9 7E00`, long-form simple values (`F8 14` for false), and map keys out of canonical byte order.

## Encoding

`encode(v) -> Vec<u8>` (also `v.encode()` / `v.to_bytes()`) emits the deterministic encoding of RFC 8949 §4.2: shortest heads, shortest exact floats (binary16 when exact, then binary32, then binary64; every NaN as `F9 7E00`), and map keys sorted byte-wise by canonical encoding. Duplicate encoded keys fail with `DuplicateMapKey`.

```blood
let value: neotales.cbor.CborValue = .Map([
    (.Unsigned(10), .Text("ten")),
    (.Unsigned(2), .Array([.Bool(true), .Null])),
])
let bytes = neotales.cbor.encode(value)?
assert neotales.cbor.decode(bytes)?.map_get_int(2) == .Some(neotales.cbor.CborValue.Array([.Bool(true), .Null]))
```

## Accessors

Every accessor returns `.None` on the wrong type; nothing coerces.

| Accessor | Returns |
| --- | --- |
| `as_u64` | `Option<u64>` for `Unsigned` |
| `as_i64` | `Option<i64>` for integers that fit; never wraps |
| `as_bytes`, `as_text`, `as_array`, `as_map`, `as_bool`, `as_f64` | Owned copy of the payload |
| `is_null`, `is_undefined` | `bool` |
| `map_get_int(key: i64)` | Value under an integer key, matched by signed value across majors 0/1 |
| `map_get_text(key: str)` | Value under a text key |
| `CborValue.signed(n: i64)` | Constructor: `Unsigned` for `n >= 0`, else `Negative(-1 - n)` |

## COSE_Key

`CoseKey` covers public keys only; no signing or key agreement happens here.

| Variant | `kty` | `crv` (-1) | Components | `alg` (3) |
| --- | --- | --- | --- | --- |
| `OkpEd25519 { alg, x }` | 1 | 6 | `x` (-2): 32 bytes | EdDSA (-8) |
| `Ec2P256 { alg, x, y }` | 2 | 1 | `x` (-2), `y` (-3): 32 bytes each | ES256 (-7) |
| `Ec2P384 { alg, x, y }` | 2 | 2 | `x` (-2), `y` (-3): 48 bytes each | ES384 (-35) |
| `Rsa { alg, n, e }` | 3 | — | `n` (-1): ≥256 bytes, `e` (-2): non-empty | RS256 (-257) |

| Function | Behaviour |
| --- | --- |
| `CoseKey.from_cbor(val)` | Validate a decoded map; unknown labels (e.g. `kid`) are ignored |
| `CoseKey.from_bytes(bytes)` | Decode exactly one key; trailing bytes fail |
| `CoseKey.from_prefix(bytes) -> (CoseKey, u64)` | Key at the front of a longer buffer (WebAuthn `attestedCredentialData`) |
| `CoseKey.to_cbor(key)` | The COSE map for a key |
| `CoseKey.to_bytes(key)` | Its deterministic encoding |
| `key.alg()` | The declared `CoseAlgorithm` |

`CoseAlgorithm.value` / `from_value` convert between the enum and its COSE integer. Failures are `CborError`: `InvalidCoseKey` for a non-map, a missing label, an unknown `kty`/`crv`/`alg`, an algorithm mismatch, or a wrongly-sized component; `TypeMismatch` when a present label holds the wrong CBOR type.

```blood
pub fn reencode(bytes: [u8]) -> Vec<u8> fails { neotales.cbor.CborError } {
    let (key, _) = neotales.cbor.CoseKey.from_prefix(bytes)?
    neotales.cbor.CoseKey.to_bytes(key)
}
```
