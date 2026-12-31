# neotales.auth.oidc

Implement OpenID Connect and OAuth 2.0 provider and relying-party flows for Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/auth/oidc --name neotales.auth.oidc
```

Manifest declares `caps: [.Clock, .Random, .Fs, .Net, .Process, .Scheduler]` through its dependencies.

## What you can do

- 🔑 Run authorization-code, refresh, device, and logout flows.
- 🌐 Fetch discovery and JWKS data through the SSRF-controlled HTTP seam.

## Example

The provider uses an `OidcStore` service and explicit Unix-second timestamps. Keep signing and digest keys in a secret store, not source code.

```blood
namespace app.main

fn demo(digest_key: Vec<u8>, signing_key: neotales.auth.oidc.SigningKey) -> () needs { neotales.auth.oidc.OidcStore, std.sys.Random, std.sys.Clock, crypto.Crypto } fails { neotales.auth.oidc.OidcError } {
    let provider = neotales.auth.oidc.OidcProvider.new(
        "https://issuer.example.com", digest_key, signing_key)?
    let (_client, _secret) = provider.register_client(neotales.auth.oidc.ClientInput {
        client_id: "rp1", name: "RP", tenant_id: "t1",
        redirect_uris: ["https://rp.example.com/cb"],
        allowed_scopes: ["openid", "offline_access"],
        grant_types: ["authorization_code", "refresh_token"],
        confidential: true, require_pkce: true,
        backchannel_logout_uri: .None,
    })?
}
```

Network requests pass through `http.Client` and the default `SsrfPolicy` refuses insecure or private destinations. DNS rebinding protection depends on the HTTP transport's dial-time checks. PKCE S256 is required by default. Raw codes, refresh tokens, and client secrets are returned once and stored as keyed digests.


**Complete the code flow.** 🔑 PKCE S256 is required by default policy, codes are single use, and refresh tokens rotate.

```blood
let code = provider.authorize(req, "user-1", "t1", "ada@example.com", now)?
let token_req = neotales.auth.oidc.TokenRequest.new("authorization_code", "rp1")
token_req.code = .Some(code.clone())
token_req.redirect_uri = .Some("https://rp.example.com/cb")
token_req.client_secret = secret.clone()
token_req.code_verifier = .Some(verifier.clone())
let tokens = provider.exchange_token(token_req, now + 10u64)?
```

**Run the relying-party side.** 🌐 Discovery and JWKS fetching sits behind an SSRF policy that refuses private destinations by default.

```blood
let cfg = neotales.auth.oidc.RpConfig.new("rp1", "https://rp.example.com/cb", "https://issuer.example.com")
let fetcher = neotales.auth.oidc.RemoteFetcher.new(neotales.auth.oidc.SsrfPolicy.new())?
let (discovery, jwks) = neotales.auth.oidc.fetch_discovery_and_jwks(fetcher, "https://issuer.example.com", now)?
let (url, txn) = neotales.auth.oidc.start_login(cfg, discovery, now)?
```

Docs: [recipes](docs/recipes.md) and [reference](docs/reference.md), including device flow, PAR, logout tokens and the not yet supported list (no client credentials grant, no implicit flow).

## Licence

[MIT](../../../LICENSE.md)
