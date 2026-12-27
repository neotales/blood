# Reference

Capability map for `neotales.auth.oidc`, from its `src/` signatures.

## Supported

| Area | Surface |
| --- | --- |
| Provider registration | `OidcProvider.new(issuer, digest_key, signing_key)`, `register_client`, `register_client_dcr` (dynamic registration, stricter), `discovery()`, `jwks()` |
| Authorization code flow | `authorize` with PKCE S256 by default (`OidcPolicy.default().require_pkce_s256 == true`), `exchange_token` with `authorization_code` |
| Refresh flow | `exchange_token` with `refresh_token`, rotation with reuse detection, scope attenuation via `TokenRequest.scope` |
| Device flow | `device_authorization`, `approve_device`, `deny_device`, `exchange_token` with `DEVICE_GRANT_TYPE`, `authorization_pending` and `slow_down` errors |
| PAR | `push_authorization_request`, `authorize_with_par` |
| Token endpoint helpers | `introspect`, `revoke`, `userinfo` |
| Logout | `build_backchannel_logout`, `sign_logout_token` |
| Signing | `SigningKey.ed25519`, `.es256`, `.es384`, `sign_id_token`, `sign_access_token`, `rotate_signing_key`, `with_retired_key`, `with_policy` |
| JWK handling | `Jwk.ed25519`, `.p256`, `.p384`, `JwkSet`, `verifier_from_jwkset`, thumbprints |
| Discovery and JWKS fetch | `RemoteFetcher.fetch_discovery`, `.fetch_jwks`, `.fetch_protected_resource`, cache TTL clamping, `SsrfPolicy` |
| Relying party | `RpConfig.new`, `start_login`, `start_social_login`, `parse_callback`, `verify_callback_state`, `exchange_code`, `refresh_tokens`, `verify_id_token`, `verify_id_token_with_jwks`, `verify_id_token_for_txn`, `fetch_userinfo`, nonce and `at_hash` checks |
| PKCE helpers | `pkce_s256_challenge`, `pkce_verifier_matches`, `pkce_value_well_formed` |

Signing algorithms in this package: EdDSA (Ed25519), ES256 and ES384.
Plain PKCE is accepted only when a non-empty challenge uses it and
`OidcPolicy.allow_plain_pkce` is set; S256 is required by default policy.

## Not yet supported

| Capability | Status |
| --- | --- |
| Client credentials grant | No `client_credentials` branch in `exchange_token`; supported grant types are `authorization_code`, `refresh_token` and the device grant |
| Resource owner password grant | Not implemented in `src/` |
| Implicit and hybrid response types | `AuthorizeRequest.response_type` must be `"code"`; other values fail validation |
| RSA signing keys (`RS256` family) | No RSA `SigningKey` constructor in `signer.blood` |
| `private_key_jwt` client authentication | Not in `src/`; confidential clients authenticate with the issued secret |
| HTTP route mounting | Not in this package: build routes over the provider methods, or use `neotales.auth.web` for the local-account routes |
| FAPI profiles beyond PKCE S256, PAR and sender-constrained tokens | Not implemented as a named profile; compose from the pieces above |

Error codes: `OidcError.code()` renders OAuth strings such as
`invalid_client`, `invalid_grant`, `authorization_pending` and
`slow_down`. `map_auth_error` translates `neotales.auth.AuthError` values
from the offline verifier.

Blood and its crypto and TLS packages are pre-alpha and unaudited. Do not
use this package in production.
