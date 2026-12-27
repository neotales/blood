# Recipes

Names below are from `lib/auth/oidc/src/` (`blood map --sig --in lib/auth`
includes this package). The provider is a state machine over the
`OidcStore` service; outbound discovery, JWKS and token HTTP goes through
the `http.Client` seam behind a fail-closed SSRF policy. Timestamps are
explicit Unix seconds. Raw codes, refresh tokens and client secrets are
returned once and stored as keyed digests.

## Run the provider: register, authorize, exchange

```blood
let signing_key = neotales.auth.oidc.SigningKey.ed25519(ed_seed_32, "ed1")?
let provider = neotales.auth.oidc.OidcProvider.new(
    "https://issuer.example.com", digest_key, signing_key)?

let (client, secret) = provider.register_client(neotales.auth.oidc.ClientInput {
    client_id: "rp1",
    name: "RP",
    tenant_id: "t1",
    redirect_uris: ["https://rp.example.com/cb"],
    allowed_scopes: ["openid", "profile", "email", "offline_access"],
    grant_types: ["authorization_code", "refresh_token"],
    confidential: true,
    require_pkce: true,
    backchannel_logout_uri: .Some("https://rp.example.com/logout"),
})?

let verifier: str = "vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv"
let code = provider.authorize(neotales.auth.oidc.AuthorizeRequest {
    client_id: "rp1",
    redirect_uri: "https://rp.example.com/cb",
    scope: "openid profile email offline_access",
    nonce: .Some("nonce-1"),
    code_challenge: .Some(neotales.auth.oidc.pkce_s256_challenge(verifier)),
    code_challenge_method: .Some("S256"),
    response_type: "code",
}, "user-1", "t1", "ada@example.com", now)?

let req = neotales.auth.oidc.TokenRequest.new("authorization_code", "rp1")
req.code = .Some(code.clone())
req.redirect_uri = .Some("https://rp.example.com/cb")
req.client_secret = secret.clone()
req.code_verifier = .Some(verifier.clone())
let tokens = provider.exchange_token(req, now + 10u64)?
assert tokens.access_token.len() > 0u64
```

`TokenRequest.new(grant_type, client_id)` fills every other field with
`.None`; set fields directly as above. `authorize` needs
`{ OidcStore, std.sys.Random }`; `exchange_token` also needs
`std.sys.Clock`. Provide `MemoryOidcStore` in tests.

## Refresh, introspect, revoke, userinfo

```blood
let refresh_req = neotales.auth.oidc.TokenRequest.new("refresh_token", "rp1")
refresh_req.refresh_token = .Some(old_refresh_token.clone())
refresh_req.client_secret = secret.clone()
let rotated = provider.exchange_token(refresh_req, now + 20u64)?

let info = provider.introspect(access_token, now + 30u64)?
assert info.active
let userinfo = provider.userinfo(access_token, now + 30u64)?
provider.revoke(access_token, "rp1", secret.clone(), now + 40u64)?
```

Refresh tokens rotate: reusing a spent refresh token is detected against
the stored family chain. `provider.discovery()` returns
`DiscoveryMetadata` and `provider.jwks()` returns the JWKS JSON string for
the discovery document routes you mount yourself.

## Device flow

```blood
let device = provider.device_authorization("rp1", .None, "openid profile", now)?
// device.user_code and device.verification_uri go to the user
provider.approve_device(device.user_code, subject, now + 10u64)?
let poll = neotales.auth.oidc.TokenRequest.new(
    neotales.auth.oidc.DEVICE_GRANT_TYPE.clone(), "rp1")
poll.device_code = .Some(device.device_code.clone())
let tokens = provider.exchange_token(poll, now + 20u64)?
```

Polling before approval fails with `authorization_pending`; polling too
fast fails with `slow_down` (`OidcError.code()` renders the OAuth error
strings). `provider.deny_device(user_code, now)` rejects a pending device.

## Pushed authorization requests (PAR)

```blood
let (request_uri, expires_in) = provider.push_authorization_request(
    authz_request, .Some(client_secret), now)?
let code = provider.authorize_with_par(request_uri, "rp1", subject, now + 5u64)?
```

## Signing keys, rotation and logout tokens

```blood
let es256 = neotales.auth.oidc.SigningKey.es256(secret_bytes, "ec256")?
let es384 = neotales.auth.oidc.SigningKey.es384(secret_bytes, "ec384")?
let rotated_provider = provider.rotate_signing_key(es256)
let with_retired = provider.with_retired_key(old_public_jwk)
let logout_jwt: str = provider.build_backchannel_logout(
    "rp1", .Some("user-1"), .Some("session-1"), now)?
```

`SigningKey.jwk(key)` gives the public JWK. `JwkSet.parse_jwks(text,
active_kid)`, `JwkSet.new(active)`, `.add_key`, `.rotate_to` and
`.verifier_keys()` manage published key sets on the relying-party side.

## Relying party: discovery, login, verify

```blood
let cfg = neotales.auth.oidc.RpConfig.new(
    "rp1", "https://rp.example.com/cb", "https://issuer.example.com")
    .with_secret(client_secret)
    .with_scopes(["openid", "profile", "email", "offline_access"])

let fetcher = neotales.auth.oidc.RemoteFetcher.new(neotales.auth.oidc.SsrfPolicy.new())?
let (discovery, jwks) = neotales.auth.oidc.fetch_discovery_and_jwks(fetcher, "https://issuer.example.com", now)?
let (authorize_url, txn_state) = neotales.auth.oidc.start_login(cfg, discovery, now)?
```

After the browser returns, check the callback and exchange the code:

```blood
let params = neotales.auth.oidc.parse_callback(query_string)?
neotales.auth.oidc.verify_callback_state(txn, params.state, now)?
let token_resp = neotales.auth.oidc.exchange_code(cfg, discovery, txn, params.code, now)?
let verifier = neotales.auth.oidc.verifier_from_jwkset(jwks)
let claims = neotales.auth.oidc.verify_id_token_with_jwks(
    cfg, jwks, token_resp.id_token, .Some("nonce-1"), now)?
let info = neotales.auth.oidc.fetch_userinfo_for_id_token(
    cfg, discovery, token_resp.access_token, claims)?
```

`refresh_tokens(cfg, discovery, refresh_token)` refreshes without a full
login. `start_social_login(cfg, authorize_endpoint, now)` builds an
authorize URL for a named endpoint instead of discovery.

## SSRF policy for remote fetching

`SsrfPolicy.new()` refuses plain HTTP and private or loopback destinations
by default. Relax one at a time and only for trusted issuers:

```blood
let policy = neotales.auth.oidc.SsrfPolicy.new()
    .with_allow_http(false)
    .with_allow_private_ips(false)
    .with_timeout_ms(5000u64)
    .with_max_response_bytes(65536u64)
let fetcher2 = neotales.auth.oidc.RemoteFetcher.new(policy)?
```

DNS rebinding protection depends on the HTTP transport dial-time checks;
the policy validates URLs before the `http.Client` seam.
