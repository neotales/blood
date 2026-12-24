# neotales.auth.oidc — agent guide

Blood OIDC/OAuth2 library (`lib/auth/oidc/`, `namespace neotales.auth.oidc`).
Read `README.md` first; this file is the copy-pasteable contract.

## Hard rules

- **Pre-alpha unaudited crypto.** Never present this as production-ready.
- **Zero raw secrets at rest or in logs.** Codes, refresh tokens, PAR
  ids, device codes, client secrets: returned once, stored only as
  keyed BLAKE3 digests (`neotales.auth.token_digest`, domains
  `oidc_code`/`oidc_refresh`/`oidc_par`/`oidc_device`/
  `oidc_client_secret`). Never format a token, secret, signing scalar,
  or full URL into errors/`Show`. `OidcError` is unit-only by design;
  `SigningKey`, `TokenResponse`, `RpTokenResponse`, `RpConfig`, and
  `OidcTransaction` deliberately have no `Show` derive.
- **SSRF fail-closed.** Every outbound URL goes through
  `validate_url` (`SsrfPolicy`) before `http.Client.execute`: HTTPS
  only, no userinfo, no `localhost`/private IP literals
  (`http.parse_ip` + `http.is_private`), redirects refused (3xx →
  `Ssrf`). Zone-id (`[::1%25eth0]`), trailing-dot `localhost.`, and
  non-canonical IPv4 (`127.1`, `0x7f000001`, `2130706433`,
  `0177.0.0.1`) literals are refused too, and transport
  `Insecure`/`Downgrade`/private-address failures map to `.Ssrf`
  (`map_client_error`). Relax only via explicit policy for loopback
  test issuers. DNS rebinding is the transport's job — say so, don't
  hand-wave it. Upstream note: `lib/auth/src/jwt_verify.blood`'s ES
  verifier path lacks `crit`/duplicate-key/size/strict-UTF-8
  hardening (Tier-2 `neotales.auth` audit); mitigated here only for
  array audiences via `payload_audiences` on verified payloads.
- **PKCE S256 mandatory by default.** `plain` rejected unless
  `allow_plain_pkce && !require_pkce_s256`. Verifier/challenge must be
  43..128 unreserved chars (`pkce_value_well_formed`).
- **Explicit time.** Every workflow takes `now: u64`. Same for the
  RP-side cache (`RemoteFetcher` TTLs are evaluated at caller `now`).
- **Keys come from the vault, by name only.** `digest_key` (32 B) and
  signing scalars are constructor inputs. Never hardcode key bytes,
  hostnames, or secrets here; never read a credential — hand secret
  reads to `system-admin`. Rotating `digest_key` invalidates all
  stored digests; signing keys rotate via `JwkSet.rotate_to` /
  `OidcProvider.rotate_signing_key` (retired keys stay verifiable).

## Layout

| File | Contents |
|---|---|
| `src/error.blood` | `OidcError` (20 unit variants), `describe`, `code`, `map_auth_error` |
| `src/jwk.blood` | `Jwk` (`ed25519`/`p256`/`p384` ctors), `canonical_thumbprint_json`/`thumbprint`, `JwkSet` (`new`/`add_key`/`rotate_to`/`parse_jwks`/`to_jwks_json`/`verifier_keys`), shared helpers: `json_quote`, `json_opt_str/u64/bool`, `json_str_array`, `list_contains`, `join_strs`, `redacted_string` |
| `src/signer.blood` | `SigningKey` (`ed25519`/`es256`/`es384`, `sign`, redacted `Show`; secret field package-private), `verifier_from_jwkset`, `sign_id_token` (`token_use: id`, `at_hash`), `sign_access_token(AccessTokenInput)` (`token_use: access`), `sign_logout_token` (`token_use: logout` + `events`), `payload_audiences`, `at_hash_for` |
| `src/discovery.blood` | `DiscoveryKind`, `discovery_url`, `DiscoveryMetadata` (`standard`/`to_json`/`parse`), `ProtectedResourceMetadata`, `SsrfPolicy` + `validate_url`, `RemoteFetcher` (linear! `close(move f)`) |
| `src/idp.blood` | `OidcProvider`, `OidcPolicy`, `OidcClientRecord`/`ClientInput`, `AuthorizeRequest`, `TokenRequest`, `TokenResponse`, `UserInfo`, `Introspection`, `DeviceAuthorization`, records, `service OidcStore` + `MemoryOidcStore`, `pkce_s256_challenge`, `pkce_verifier_matches` |
| `src/rp.blood` | `RpConfig`, `OidcTransaction`, `start_login`, `start_social_login`, `parse_callback`, `verify_callback_state`, `exchange_code`, `refresh_tokens`, `verify_id_token(_with_jwks)`, `fetch_userinfo`, `fetch_discovery_and_jwks`, `url_encode`/`url_decode` |
| `src/oidc_tests.blood` | 42 zero-socket tests (see README) |

## Exact signatures (most-used)

```blood
SigningKey.ed25519(seed: [u8; 32], kid: str) -> SigningKey fails { OidcError }
SigningKey.es256(secret: [u8], kid: str) -> SigningKey fails { OidcError }   // ES384 takes 48-byte secret
SigningKey.sign(k, payload_json: str) -> str fails { OidcError }
verifier_from_jwkset(set: JwkSet) -> neotales.auth.JwtVerifier
JwkSet.parse_jwks(text: str, active_kid: str) -> JwkSet fails { OidcError }  // "" = first key
RemoteFetcher.new(policy: SsrfPolicy) -> RemoteFetcher fails { OidcError }   // linear: defer close(move f)
RemoteFetcher.fetch_discovery(f, issuer: str, kind: DiscoveryKind, now: u64) -> DiscoveryMetadata needs { http.Client }
RemoteFetcher.fetch_jwks(f, url: str, now: u64) -> JwkSet needs { http.Client }
OidcProvider.new(issuer: str, digest_key: Vec<u8>, signing_key: SigningKey) -> OidcProvider fails { OidcError }   // digest_key must be 32 B
OidcProvider.register_client(p, input: ClientInput) -> (OidcClientRecord, Option<str>) needs { OidcStore, std.sys.Random, std.sys.Clock }
OidcProvider.register_client_dcr(p, input: ClientInput) -> (OidcClientRecord, Option<str>)  // same needs
OidcProvider.authorize(p, req: AuthorizeRequest, user_id: str, tenant_id: str, email: str, now: u64) -> str needs { OidcStore, std.sys.Random }
OidcProvider.push_authorization_request(p, req, client_secret: Option<str>, now: u64) -> (str, u64)  // (request_uri, expires_in); PAR endpoint authenticates the client
OidcProvider.authorize_with_par(p, request_uri: str, client_id: str, subject: AuthorizedSubject, now) -> str   // issuer-prefix + client binding checked before consumption
OidcProvider.exchange_token(p, req: TokenRequest, now: u64) -> TokenResponse needs { OidcStore, std.sys.Random, std.sys.Clock }
OidcProvider.userinfo(p, access_token: str, now: u64) -> UserInfo needs { OidcStore }
OidcProvider.introspect(p, token: str, now: u64) -> Introspection needs { OidcStore }  // inactive never fails
OidcProvider.revoke(p, token: str, client_id: str, client_secret: Option<str>, now: u64) -> () needs { OidcStore }
OidcProvider.device_authorization(p, client_id: str, client_secret: Option<str>, scope: str, now: u64) -> DeviceAuthorization needs { OidcStore, std.sys.Random }
OidcProvider.approve_device(p, user_code, subject: AuthorizedSubject, now) / deny_device(p, user_code, now) needs { OidcStore }
OidcProvider.build_backchannel_logout(p, audience_client_id, subject: Option<str>, session_id: Option<str>, now) -> str needs { std.sys.Random, std.sys.Clock }
start_login(c: RpConfig, discovery: DiscoveryMetadata, now: u64) -> (str, OidcTransaction) needs { std.sys.Random }
start_social_login(c, authorize_endpoint: str, now) -> (str, OidcTransaction)  // same needs
exchange_code(c, discovery, txn: OidcTransaction, code: str, now: u64) -> RpTokenResponse needs { http.Client }   // now re-checks txn expiry
verify_id_token(c, verifier: neotales.auth.JwtVerifier, id_token: str, expected_nonce: Option<str>, now: u64) -> RpClaims fails { OidcError }   // exact iss, iat, azp, token_use/events
verify_id_token_for_txn(c, verifier, txn, id_token, now) / verify_id_token_with_access_token(..., access_token) -> RpClaims   // txn expiry+nonce; required at_hash
fetch_userinfo(c, discovery, access_token: str, expected_sub: Option<str>) -> RpUserInfo needs { http.Client }
fetch_userinfo_for_id_token(c, discovery, access_token, claims: RpClaims) -> RpUserInfo needs { http.Client }   // sub bound to ID token (Core §5.3.4)
RemoteFetcher.invalidate(f, url: str) -> ()   // drop cached doc (key rotation)
sign_access_token(key, input: AccessTokenInput) -> str fails { OidcError }
fetch_discovery_and_jwks(fetcher, issuer: str, now: u64) -> (DiscoveryMetadata, JwkSet) needs { http.Client }
pkce_s256_challenge(verifier: str) -> str
```

## Wiring templates

IdP (tests/dev):

```blood
test "flow" {
    provide { MemoryOidcStore, std.sys.Random.Live, std.sys.Clock.Fixed } {
        let p = OidcProvider.new("https://issuer.example.com", digest_key, signing_key)?
        // register_client(...)? -> authorize(...)? -> exchange_token(...)?
    }
}
```

RP (zero-socket):

```blood
provide { http.Client.Stub(stub_cfg), std.sys.Random.Live } {
    let fetcher = RemoteFetcher.new(SsrfPolicy.new())?
    defer RemoteFetcher.close(move fetcher)   // LINEAR: must consume on every path
    let (discovery, jwks) = fetch_discovery_and_jwks(fetcher, issuer, now)?
    // ...
}
```

Stub routes: `http.StubRoute.text(http.Method.Get, http.StubMatch.Exact { path }, 200u16, body)`
or `http.StubRoute.ok(method, matcher, status, headers, body_bytes)` when
you need `Cache-Control`. Assert with `http.ClientStubCtrl.request_count()`
/ `.requests()`.

## Blood idioms that bite here

- `let` is mutable — never `let mut`. No `as` casts, no bare
  `Some(x)` (`.Some(x)`), no `::`. Interpolation inner literals are
  written **unescaped**: `"${f("x")}"`, never `"${f(\"x\")}"`.
- `.find()` **fails** with `std.NotFound`: wrap in try/catch → `Option`.
- `@derive(Clone)` is rejected (Clone is automatic for non-linear
  types); don't derive it. Only `RemoteFetcher` is linear — consume
  or `defer …close(move x)`. `SigningKey`/`OidcProvider` are ordinary
  cloneable values (their secret fields are package-private).
- Catch re-fail arm is spelled `_ => ?` (not `e => ?`). Name expected
  variants (`OidcError.Store => fail .InvalidGrant, _ => ?`) — a bare
  `_ => fallback` that swallows a failure trips lint.
- `std.sys.Random.Fixed` returns the *same* bytes every call — code
  flows need `Random.Live` (uniqueness) with explicit `now` values;
  `Clock.Fixed` is fine because time is a parameter.
- JWKS/discovery parsing is deliberately small (flat objects + string
  arrays via `json_str_array`); nested/exotic provider JSON is the
  app's problem — fail `.Discovery`/`.Jwks`, never guess.
- `neotales.auth.JwtVerifier` surfaces string-form `aud` only for ES
  tokens; `verify_id_token` re-reads array audiences from the
  (signature-verified) payload via `payload_audiences`.

## Anti-patterns

- Accepting `plain` PKCE, skipping the verifier check, or consuming
  a code before PKCE/redirect/client checks pass (exchange consumes
  only after all bindings pass — keep it that way).
- Refresh replay tolerance: a rotated token presented again MUST
  revoke the family (`refresh_grant` does this before failing).
- Fetching JWKS/discovery without `validate_url`, following redirects,
  or caching past the clamped TTL.
- Verifying an ID token without `nonce` comparison when the
  transaction carries one (use `verify_id_token_for_txn`), or
  presenting ID/logout tokens as access tokens (or vice versa):
  `token_use` + `events` are enforced on both sides now.
- trusting any *unverified* payload decode for authorization —
  `unverified_payload_json` was removed; revocation verifies the
  signature first and re-reads audiences from the verified payload
  (`payload_audiences`).
- Storing raw codes/tokens/secrets in a custom `OidcStore` layer —
  persist digests only (the memory store is the reference).
- Never logging `TokenResponse`/`RpTokenResponse`/transactions.
- Editing `lib/README.md` or root `AGENTS.md` for this package (the
  integrator owns registry rows); keep changes in `lib/auth/oidc/`
  except the root `package.lock` entry `blood pkg lock` maintains.

## Verification (must run, report exact output)

```sh
blood check
blood test lib/auth/oidc/
blood lint lib/auth/oidc/   # 0 findings; repo-wide advice may pre-exist elsewhere
```

Commit on the task branch (never `main`/`master`; default branch is
`dev` upstream).
