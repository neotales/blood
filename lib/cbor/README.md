# neotales.cbor

Strict RFC 8949 CBOR encoding and decoding, plus COSE_Key (RFC 9052/9053) public-key handling, for Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.5 --path lib/cbor --name neotales.cbor
```

## What you can do

**Decode one value, or a prefix of a longer buffer.** 🧭 `decode` rejects trailing bytes; `decode_prefix` stops after the first complete item and reports how many bytes it consumed, which is the shape WebAuthn `attestedCredentialData` needs.

```blood
pub fn credential_key(bytes: [u8]) -> (neotales.cbor.CoseKey, u64) fails { neotales.cbor.CborError } {
    neotales.cbor.CoseKey.from_prefix(bytes)?
}
```

**Encode deterministically.** 🔒 `encode` always emits the RFC 8949 §4.2 deterministic form: shortest integer/length heads, the shortest exact float encoding (including the canonical NaN `F9 7E00`), and map keys sorted byte-wise by their canonical encodings. A map with duplicate keys fails instead of emitting an ambiguous document.

```blood
pub fn sorted_map() -> Vec<u8> fails { neotales.cbor.CborError } {
    let value: neotales.cbor.CborValue = .Map([
        (.Text("b"), .Unsigned(32)),
        (.Text("a"), .Unsigned(1)),
    ])
    neotales.cbor.encode(value)?
}
```

**Read the strict limits.** 🛡️ The decoder rejects indefinite-length items, reserved additional information, invalid UTF-8 text, duplicate map keys (compared by canonical key encoding, so two spellings of one key still collide), and any input past the `CborLimits` depth, item, and byte caps. Negatives keep the full major-type-1 range: `Negative(n)` holds `-1 - n`, so `-2^64` round-trips losslessly and `as_i64` answers `.None` rather than wrapping.

**Work with COSE keys.** 🔑 `CoseKey` accepts the four public-key shapes authenticators emit — Ed25519, ES256/P-256, ES384/P-384, and RS256 (modulus at least 256 bytes) — and rejects algorithm/curve mismatches and wrongly-sized components. `to_bytes` re-encodes a validated key deterministically.

```blood
pub fn ed25519_key(x: Vec<u8>) -> neotales.cbor.CoseKey fails { neotales.cbor.CborError } {
    let key = neotales.cbor.CoseKey.OkpEd25519 { alg: neotales.cbor.CoseAlgorithm.EdDsa, x: x }
    neotales.cbor.CoseKey.from_bytes(neotales.cbor.CoseKey.to_bytes(key))?
}
```

**Require canonical input.** 📏 Passing `CborLimits { require_canonical: true, .. }` to `decode_with_limits` additionally rejects non-minimal heads, non-shortest floats, non-canonical NaNs, long-form simple values, and map keys out of deterministic order.

**Read the reference.** 📚 [Reference and recipes](docs/reference-and-recipes.md) documents every value form, limit, accessor, and COSE conversion, with pasteable Blood snippets.

## Licence

[MIT](../../LICENSE.md)
