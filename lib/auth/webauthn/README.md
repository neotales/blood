# neotales.auth.webauthn

Verifies WebAuthn (passkey) registration and authentication ceremonies in pure Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.5 --path lib/auth/webauthn --name neotales.auth.webauthn
```

Blood and its crypto packages are pre-alpha and unaudited. Do not use this package in production.

## What you can do

**Verify a registration.** 🔐 `verify_registration` decodes the `attestationObject`, validates `clientDataJSON` (`webauthn.create`, challenge, origin, cross-origin policy), checks `rpIdHash`, `UP`/`UV`, and attested credential data, converts the COSE key, and verifies the attestation statement. All four formats are supported: `none`, `packed` (self-attestation and `x5c`), `fido-u2f`, and `apple` (including the nonce extension `1.2.840.113635.100.8.2`).

```blood
let opts = neotales.auth.webauthn.RegistrationVerifyOptions {
    rp_id: "example.com",
    expected_origin: "https://example.com",
    expected_challenge: challenge,
    require_user_verification: true,
    allow_cross_origin: false,
    now_unix: .Some(now),
}
let verified = neotales.auth.webauthn.verify_registration(attestation_object, client_data_json, opts)?
// Persist verified.credential_id, verified.public_key (or verified.cose_key),
// and verified.sign_count. verified.attestation_certs holds the parsed
// x5c chain (leaf first) for the caller's trust-anchor checks.
```

**Verify an authentication.** 🔑 `verify_assertion` validates `clientDataJSON` (`webauthn.get`), `rpIdHash`, and `UP`/`UV`, verifies the signature over `authenticatorData || SHA-256(clientDataJSON)` under the stored key (Ed25519, ES256, ES384, and RS256), and enforces the `signCount` anti-cloning rule: when either counter is non-zero the new count must strictly increase, while two zero counters pass (synced passkeys).

```blood
let verified = neotales.auth.webauthn.verify_assertion(
    authenticator_data, client_data_json, signature, stored_public_key,
    neotales.auth.webauthn.AssertionVerifyOptions {
        rp_id: "example.com",
        expected_origin: "https://example.com",
        expected_challenge: challenge,
        stored_sign_count: stored_count,
        require_user_verification: true,
        allow_cross_origin: false,
    })?
// Persist verified.new_sign_count as the stored count.
```

**Parse the pieces yourself.** 🧭 `AuthenticatorData.parse` handles the §6.1 layout (flags `UP`/`UV`/`BE`/`BS`/`AT`/`ED`, `BS` without `BE` rejected, credential id 1..=1023 bytes, one CBOR COSE_Key, optional extensions map, trailing bytes rejected). `parse_client_data` / `validate_client_data` apply strict JSON parsing (duplicate keys and lone surrogates rejected, 16384-byte cap) and canonical unpadded-base64url challenge decoding compared with `std.crypto.ct_eq`. `cose_key_to_public_key` bridges a `neotales.cbor.CoseKey` to a validated `neotales.x509.PublicKey` — EC points are checked on-curve by the X.509 backend, and RSA requires a ≥2048-bit modulus with an odd exponent ≥ 3.

```blood
let auth = neotales.auth.webauthn.AuthenticatorData.parse(authenticator_data)?
if auth.user_verified() && auth.sign_count > stored_count {
    // proceed
}
```

## Limitations

- No attestation trust-chain validation: `packed`/`fido-u2f`/`apple` return the parsed `x5c` certificates for the caller to check against FIDO MDS or vendor roots. When `now_unix` is set, every returned certificate must still be inside its validity window.
- Algorithms are restricted to EdDSA (-8), ES256 (-7), ES384 (-35), and RS256 (-257); a `packed` statement's `alg` must match the signing key.
- Errors are unit-only (`WebAuthnError`): no credential ids, challenges, origins, or key material appear in failures.

## Licence

[MIT](../../LICENSE.md)
