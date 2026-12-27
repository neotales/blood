# neotales.uuid reference

Namespace: `neotales.uuid`. RFC 9562. Blood crypto is pre-alpha and unaudited; do not use this package as a production security boundary.

## Types

- `Uuid`: 16 big-endian octets. `Copy`, ordered by octet, hashable. Default is nil.
- `UuidError`: `.InvalidLength`, `.InvalidHex`, `.InvalidFormat`, `.InvalidTimestamp`, `.RandomFailed`. `UuidError.describe(e)` never echoes rejected input.
- `UuidVariant`: `.Ncs`, `.Rfc4122`, `.Microsoft`, `.Future`. `UuidVariant.describe(v)`.
- `UuidVersion`: `.V1` to `.V8`, `.Custom(u8)`. `UuidVersion.describe(v)`.
- `V7Generator`: stateful monotonic v7 generator; `V7Generator.new()`, `next(gen)`.
- Constants: `NAMESPACE_DNS` (`6ba7b810-9dad-11d1-80b4-00c04fd430c8`), `NAMESPACE_URL` (`...11...`), `NAMESPACE_OID` (`...12...`), `NAMESPACE_X500` (`...14...`), `V7_MAX_UNIX_MS = 281474976710655`.

## Constructors and generation

| Function | Needs | Fails | Notes |
| --- | --- | --- | --- |
| `Uuid.parse(s)` | - | `UuidError` | Hyphenated, simple, braced, URN forms |
| `Uuid.from_bytes(bytes)` | - | `UuidError` | Exactly 16 octets, verbatim bits |
| `Uuid.from_array(bytes)` | - | - | 16-octet array, verbatim bits |
| `Uuid.nil()`, `Uuid.max()` | - | - | Sentinels |
| `Uuid.v3(namespace, name)` | - | - | MD5, deterministic |
| `Uuid.v5(namespace, name)` | - | - | SHA-1, deterministic |
| `Uuid.v4()` | `std.sys.Random` | `UuidError.RandomFailed` | OS CSPRNG |
| `Uuid.v4_from_bytes(random)` | - | `UuidError.InvalidLength` | Exactly 16 octets |
| `Uuid.v7()` | `std.sys.Clock`, `std.sys.Random` | `UuidError` | 48-bit ms timestamp plus 74 random bits |
| `Uuid.v7_from_parts(unix_ms, rand_bytes)` | - | `UuidError` | Exactly 10 octets; ms at most `V7_MAX_UNIX_MS` |
| `V7Generator.next(gen)` | `std.sys.Clock`, `std.sys.Random` | `UuidError` | Strictly increasing per generator |

## Inspection and formatting

`as_bytes(u) -> [u8; 16]`, `to_bytes(u) -> Vec<u8>`, `version(u) -> u8` (high nibble of octet 6), `variant(u) -> UuidVariant`, `rfc_version(u) -> Option<UuidVersion>` (`.Some` only for the `Rfc4122` variant; other nibbles read `.Custom(n)`), `timestamp_ms(u) -> Option<u64>` (`.Some` only for v7 with the `Rfc4122` variant), `is_nil(u)`, `is_max(u)`.

Text forms: `to_hyphenated(u)` and `to_string(u)` (canonical lowercase 8-4-4-4-12), `to_upper(u)`, `to_simple(u)` (32 lowercase hex digits), `to_urn(u)`, `to_braced(u)`.

`std.Show` writes the canonical lowercase hyphenated form. `std.Json` encodes as that quoted string and decodes via `Uuid.parse`, mapping failures to a JSON bad-input error naming `uuid`.

## Not supported

- Generating versions 1, 2, 6, or 8. `rfc_version()` recognizes them on parsed values.
- Lenient parsing: no whitespace trimming, no other lengths or framings.
- Production cryptographic guarantees. See the package README warning.
