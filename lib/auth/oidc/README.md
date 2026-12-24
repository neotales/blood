# neotales.auth.oidc

OpenID Connect 1.0 / OAuth 2.0 for Blood: a pure provider (IdP) state
machine — authorization code + PKCE, PAR, refresh rotation with
replay detection, UserInfo, introspection, revocation, backchannel
logout, device authorization, dynamic client registration — plus the
relying-party / social OAuth2 client (discovery, JWKS with SSRF policy
+ cache TTL, code exchange, ID-token verification). Built on
`neotales.auth`'s offline JWT verifier; signing is EdDSA, ES256, or
ES384 (default parity with vaelx-auth-oidc).

> **⚠ Pre-alpha, unaudited crypto.** Blood (`anomalyco/blood`) is
> pre-alpha with no compatibility guarantees before 1.0, and its
> crypto/TLS (`std.crypto`, `neotales.crypto`, `pkg/jwt`, `pkg/http`)
> is **unaudited — do not use this package for production identity
> yet**. Suitable for feature parity, loopback testing, and staging
> pilots behind a production cutover gate (audited crypto decision).

## Design

- **One network seam.** The IdP core is pure over the `OidcStore`
  service (`MemoryOidcStore` for tests). All outbound HTTP — discovery,
  JWKS, token exchange, UserInfo — goes through `http.Client` under a
  fail-closed `SsrfPolicy`: HTTPS only, private/loopback/RFC 6890 IP
  literals and `localhost` refused via `http.parse_ip`/`http.is_private`,
  embedded userinfo refused, redirects never followed (any 3xx is
  `Ssrf`), response body capped. Relax with
  `SsrfPolicy.with_allow_http(true).with_allow_private_ips(true)` only
  for trusted loopback test issuers.
- **DNS-rebinding caveat.** Hostnames are not resolved by the policy;
  a public name resolving to a private address is only stopped by the
  `http.Client` transport's dial-time checks. Literal-IP/`localhost`
  SSRF is refused before any request is made (tested: stub sees zero
  requests).
- **PKCE S256 is mandatory by default** on the provider
  (`OidcPolicy.require_pkce_s256: true`, and per-client
  `require_pkce`); `plain` is rejected unless the policy explicitly
  sets `allow_plain_pkce` *and* PKCE is not required.
- **Zero raw secrets at rest.** Codes, refresh tokens, PAR ids,
  device codes, and client secrets are returned exactly once and
  stored only as keyed BLAKE3 digests (`neotales.auth.token_digest`,
  domain-separated). Signing keys never enter the store or a `Jwk`;
  `SigningKey` renders redacted under `Show`.
- **Explicit time.** Every workflow takes `now: u64` (Unix seconds).
- **Key rotation.** `JwkSet.rotate_to` / `OidcProvider.rotate_signing_key`
  retire the old key to verification-only; retired keys stay in JWKS
  so in-flight tokens keep verifying. `kid` defaults to the RFC 7638
  SHA-256 thumbprint when a constructor gets an empty `kid`.

## Package layout

| File | Contents |
|---|---|
| `src/error.blood` | `OidcError` (20 unit variants) + `describe`/`code`/`map_auth_error` |
| `src/jwk.blood` | `Jwk` (OKP Ed25519, EC P-256/P-384), RFC 7638 thumbprint, `JwkSet` rotation + JWKS parse/serialize, shared JSON helpers |
| `src/signer.blood` | `SigningKey` (EdDSA/ES256/ES384), `sign_id_token`, `sign_access_token`, `sign_logout_token`, `verifier_from_jwkset` bridge |
| `src/discovery.blood` | `DiscoveryMetadata`, `ProtectedResourceMetadata`, well-known paths, `SsrfPolicy`, `RemoteFetcher` (`pkg/cache` TTL + `Cache-Control: max-age` clamp) |
| `src/idp.blood` | `OidcProvider`, `OidcStore` service + `MemoryOidcStore`, all provider flows |
| `src/rp.blood` | `RpConfig`, `OidcTransaction`, `start_login`/`start_social_login`, callback parsing, `exchange_code`, `refresh_tokens`, `verify_id_token`, `fetch_userinfo` |
| `src/oidc_tests.blood` | 42 zero-socket tests |

Deps: `neotales.auth`, `neotales.crypto`, `neotales.uuid`, `jwt`
(`.Blood`), `http` (`.Blood`), `cache` (`.Blood`).

## Quickstart — provider (in-memory)

```blood
namespace app.main

fn demo() -> () needs { neotales.auth.oidc.OidcStore, std.sys.Random, std.sys.Clock } fails { neotales.auth.oidc.OidcError } {
    // signing_key / digest_key come from your vault (system-admin); never hardcode.
    let provider = neotales.auth.oidc.OidcProvider.new(
        "https://issuer.example.com", digest_key, signing_key)?
    let (client, _secret) = provider.register_client(neotales.auth.oidc.ClientInput {
        client_id: "rp1", name: "RP", tenant_id: "t1",
        redirect_uris: ["https://rp.example.com/cb"],
        allowed_scopes: ["openid", "offline_access"],
        grant_types: ["authorization_code", "refresh_token"],
        confidential: true, require_pkce: true,
        backchannel_logout_uri: .None,
    })?
    // ... authorize() with the authenticated subject, then exchange_token() ...
}

test "demo" {
    provide { neotales.auth.oidc.MemoryOidcStore, std.sys.Random.Live, std.sys.Clock.Fixed } {
        demo()?
    }
}
```

Provider surface (all take explicit `now`; store = `OidcStore`):

| Method | Flow |
|---|---|
| `register_client(input)` / `register_client_dcr(input)` | static / RFC 7591 registration; secret returned once |
| `authorize(req, user, tenant, email, now)` | code + PKCE validation → raw code |
| `push_authorization_request(req, secret, now)` / `authorize_with_par(uri, client_id, subject, now)` | RFC 9126 PAR (client-authenticated, client/issuer-bound) → code |
| `exchange_token(req, now)` | dispatch on `grant_type`: `authorization_code`, `refresh_token` (rotation + replay family revoke), device grant |
| `userinfo(access, now)` / `introspect(token, now)` | verified, revocation-aware |
| `revoke(token, client_id, secret, now)` | RFC 7009 (unknown tokens succeed) |
| `build_backchannel_logout(client, sub, sid, now)` | signed logout JWT (delivery is the app's HTTP job) |
| `device_authorization(client, secret, scope, now)` / `approve_device(user_code, subject, now)` / `deny_device` | RFC 8628 lifecycle (atomic single-use consumption) |

## Quickstart — relying party / social login

```blood
provide {
    http.Client.Stub(stub_cfg),          // tests; production: your http.Client layer
    std.sys.Random.Live
} {
    let rp = RpConfig.new("rp1", "https://rp.example.com/cb", "https://issuer.example.com")
        .with_secret(client_secret)
    let fetcher = RemoteFetcher.new(SsrfPolicy.new())?
    defer RemoteFetcher.close(move fetcher)
    let (discovery, jwks) = fetch_discovery_and_jwks(fetcher, "https://issuer.example.com", now)?
    let (authorize_url, txn) = start_login(rp.clone(), discovery.clone(), now)?
    // redirect the browser to authorize_url; persist txn server-side (hashed)
    let params = parse_callback(query)?
    verify_callback_state(txn.clone(), params.state.clone(), now)?
    let tokens = exchange_code(rp.clone(), discovery.clone(), txn.clone(), params.code ?? "", now)?
    let claims = verify_id_token_with_jwks(rp.clone(), jwks.clone(), tokens.id_token ?? "", .Some(txn.nonce.clone()), now)?
    // claims.sub / claims.email identify the user — never trust unsigned claims
}
```

Notes:

- `RemoteFetcher` is **linear** (it owns the shared cache): register
  `defer RemoteFetcher.close(move fetcher)` at creation.
- `exchange_code` sends the secret as `client_secret_post` (the
  vaelkeep RP shape). Providers that require HTTP Basic client auth
  need a raw `http.Client` call at the app boundary — the transaction,
  PKCE, and verification logic here is unchanged by that choice.
- Social providers without discovery: `start_social_login(rp,
  authorize_endpoint, now)` + a hand-built `DiscoveryMetadata` whose
  `token_endpoint`/`userinfo_endpoint` point at the provider.
- ID-token verification pins `iss` *exactly* against the configured
  issuer (empty issuer fails closed unless
  `RpConfig.with_allow_unpinned_issuer(true)` was set explicitly for
  social flows), requires `iat`, `aud` membership for your
  `client_id` (string or array form), the `azp` rules, and rejects
  access/logout tokens (`token_use`/`events`), then enforces `exp`
  via the offline verifier and compares `nonce` in constant time.
  `auth`'s verifier only surfaces string `aud` for ES tokens, so the
  RP re-reads audiences from the verified payload — still
  signature-checked first. Use `verify_id_token_for_txn` (expiry +
  nonce) and `verify_id_token_with_access_token` (required matching
  `at_hash`) where applicable, and `fetch_userinfo_for_id_token` so
  the UserInfo `sub` is bound to the ID token (OIDC Core §5.3.4).
- Tokens minted here carry `token_use` (`id`/`access`/`logout`):
  UserInfo/introspection accept only access tokens for this issuer
  with the `openid` scope, and ID-token verification rejects
  non-`id` token_use and any `events` claim (RFC 8725 §3.11). The
  upstream signers always emit `typ: JWT`, so `token_use` is the
  distinguishing claim (distinct `typ` values await upstream).
- Cached discovery/JWKS: TTL = clamp(`Cache-Control: max-age`
  (case-insensitive, directive-boundary matched),
  60 s … 3600 s), default 300 s; `no-store`/`no-cache` are never
  cached and documents are cached only after a successful parse
  (and, for discovery, an exact `issuer` match per OIDC Discovery
  1.0 §4.3). Second fetch inside the TTL makes no HTTP request
  (tested via stub request counts). Call
  `RemoteFetcher.invalidate(url)` on unknown-`kid` key rotation.
- Known upstream workaround: `neotales.auth`'s ES256/ES384 verifier
  path (`lib/auth/src/jwt_verify.blood`) currently lacks `crit`/
  `b64`/`zip`/`enc` rejection, duplicate-key and size limits, and
  strict-UTF-8 header/payload decoding, and drops array `aud` for
  ES tokens. It is scheduled for the Tier-2 `neotales.auth` audit;
  this package mitigates the array-`aud` loss by re-reading
  audiences from the *signature-verified* payload
  (`payload_audiences`) in RP checks and revocation, but does not
  claim the missing header hardening until upstream lands it.

## Signing keys

```blood
let key = SigningKey.es384(secret48, "")?          // kid = RFC 7638 thumbprint
let jwt = key.sign(payload_json)?                  // compact JWS
let verifier = verifier_from_jwkset(published_set) // neotales.auth.JwtVerifier
```

Constructors: `SigningKey.ed25519(seed32, kid)`, `.es256(secret32, kid)`,
`.es384(secret48, kid)` — each validates the scalar through
`neotales.crypto` and derives the public `Jwk`. IdP helpers:
`sign_id_token`, `sign_access_token`, `sign_logout_token` build the
standard claim sets (logout tokens carry the
`http://schemas.openid.net/event/backchannel-logout` event and no
`nonce`, per OIDC Back-Channel Logout 1.0 §2.4).

## Errors

`OidcError` is unit-only (nothing secret or internal can leak):
`Discovery`, `Jwks`, `Token`, `Pkce`, `StateMismatch`,
`NonceMismatch`, `Ssrf`, `Expired`, `InvalidClient`, `InvalidGrant`,
`InvalidRequest`, `InvalidScope`, `UnauthorizedClient`,
`UnsupportedGrantType`, `UnsupportedAlg`, `Crypto`, `Store`,
`AuthorizationPending`, `SlowDown`, `AccessDenied`.
`OidcError.code()` maps provider failures to RFC 6749 §5.2 strings.

## Tests

```sh
blood check
blood test lib/auth/oidc/
blood lint lib/auth/oidc/
```

Zero-socket: `http.Client.Stub` + `MemoryOidcStore` + `Clock.Fixed` +
explicit `now`, covering thumbprint/rotation, EdDSA/ES256/ES384
sign+verify and downgrade rejection, discovery/JWKS cache TTL and
SSRF refusal (including zero-request assertions), the full IdP matrix
(PKCE required/plain rejection, PAR single-use, refresh rotation +
replay family revocation, introspect/revoke/UserInfo, device
pending/slow_down/denied/approved, backchannel logout shape, DCR
strictness, expired-code and unknown-client failures), and RP flows
(RFC 7636 vector, state/nonce mismatch, aud/iss rejection, stubbed
exchange + UserInfo), plus regression tests for cross-token
confusion, discovery issuer mismatch, DCR userinfo bypass, SSRF
zone/trailing-dot/non-canonical-IPv4 forms, PAR client binding and
UTF-8 safety, `Cache-Control` overflow/case/`no-store`, JWKS
mixed-family/`use`/`key_ops`/`alg`/duplicate-kid/off-curve points,
`azp`/`iat`/`at_hash`, UserInfo `sub` binding, email-scope gating,
atomic device consumption, refresh scope attenuation, and
multi-audience ES256 revocation.
